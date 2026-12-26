// ApiVin.cpp - moduł wyszukiwania części na podstawie numeru VIN
#include <set>
#include <stdexcept>
#include <vector>

#include "Api.h"
#include "VinDecoder.h"

using http::HttpError;
using http::Request;
using http::Response;

namespace {

const char* kVehicleColumns =
    "v.id, v.make, v.model, v.generation, v.engine, v.fuel, v.year_from AS yearFrom, v.year_to AS yearTo";

bool yearInRange(int year, long long from, bool hasTo, long long to) {
    return year >= from && (!hasTo || year <= to);
}

}  // namespace

void Api::registerVinRoutes() {
    add("GET", "/api/vin/:vin", Access::Employee, [this](const Request& req, Response&, const User*) {
        std::string vin = VinDecoder::normalize(req.params.at("vin"));
        std::string error = VinDecoder::validate(vin);
        if (!error.empty()) throw HttpError(400, error);

        VinInfo info = VinDecoder::decode(vin, VinDecoder::currentYear());

        Json result = Json::object();
        result["vin"] = info.vin;
        result["wmi"] = info.wmi;
        result["vds"] = info.vds;
        result["vis"] = info.vis;
        result["region"] = info.region;
        result["country"] = info.country;
        result["yearCode"] = std::string(1, info.yearCode);
        result["modelYear"] = info.modelYear;
        result["alternativeYear"] = info.alternativeYear;
        result["plantCode"] = std::string(1, info.plantCode);
        result["serialNumber"] = info.serialNumber;
        result["checkDigit"] = std::string(1, info.checkDigit);
        result["expectedCheckDigit"] = std::string(1, info.expectedCheckDigit);
        result["checkDigitValid"] = info.checkDigitValid;

        // 1. Producent na podstawie kodu WMI
        Json manufacturer = db_.queryOneJson("SELECT wmi, make, description FROM wmi_codes WHERE wmi = ?", info.wmi);
        result["manufacturer"] = manufacturer;
        std::string make;
        if (!manufacturer.isNull()) {
            Statement st = db_.query("SELECT make FROM wmi_codes WHERE wmi = ?", info.wmi);
            if (st.step()) make = st.getText(0);
        }

        // 2. Ustalenie modelu: wzorce VDS + zakres lat produkcji
        std::vector<long long> vehicleIds;
        std::string matchType = "none";
        if (auto manual = param::optInteger(req, "vehicleId")) {
            if (db_.scalar("SELECT COUNT(*) FROM vehicles WHERE id = ?", *manual) == 0)
                throw HttpError(404, "Nie znaleziono pojazdu");
            vehicleIds.push_back(*manual);
            matchType = "manual";
        } else {
            std::set<long long> seen;
            Statement st = db_.query(
                "SELECT vp.vds_pattern, v.id, v.year_from, v.year_to FROM vin_patterns vp "
                "JOIN vehicles v ON v.id = vp.vehicle_id WHERE vp.wmi = ?", info.wmi);
            while (st.step()) {
                if (!VinDecoder::matchesPattern(info.vds, st.getText(0))) continue;
                long long id = st.getInt(1);
                long long from = st.getInt(2);
                bool hasTo = !st.isNull(3);
                long long to = st.getInt(3);
                bool yearOk = info.modelYear == 0 ||  // brak kodu roku - nie filtrujemy po latach
                              yearInRange(info.modelYear, from, hasTo, to) ||
                              (info.alternativeYear && yearInRange(info.alternativeYear, from, hasTo, to));
                if (yearOk && seen.insert(id).second) vehicleIds.push_back(id);
            }
            if (!vehicleIds.empty()) matchType = "vin";
        }
        result["matchType"] = matchType;

        Json vehicles = Json::array();
        for (long long id : vehicleIds)
            vehicles.push(db_.queryOneJson(std::string("SELECT ") + kVehicleColumns + " FROM vehicles v WHERE v.id = ?", id));
        result["vehicles"] = vehicles;

        // 3. Brak dopasowania - propozycje pojazdów do ręcznego wyboru
        if (vehicleIds.empty()) {
            Json candidates = make.empty() ? Json::array()
                : db_.queryJson(std::string("SELECT ") + kVehicleColumns +
                                " FROM vehicles v WHERE v.make = ? ORDER BY v.model, v.year_from", make);
            if (candidates.size() == 0)
                candidates = db_.queryJson(std::string("SELECT ") + kVehicleColumns +
                                           " FROM vehicles v ORDER BY v.make, v.model, v.year_from");
            result["candidates"] = candidates;
            result["parts"] = Json::array();
            return result;
        }

        // 4. Części kompatybilne z ustalonym pojazdem (z filtrami)
        std::string sql =
            "SELECT DISTINCT p.id, p.catalog_number AS catalogNumber, p.name, c.name AS category, "
            "m.name AS manufacturer, p.price, p.quantity, p.min_quantity AS minQuantity, p.location "
            "FROM products p JOIN product_vehicles pv ON pv.product_id = p.id "
            "LEFT JOIN categories c ON c.id = p.category_id LEFT JOIN manufacturers m ON m.id = p.manufacturer_id "
            "WHERE pv.vehicle_id IN (";
        std::vector<DbValue> args;
        for (size_t i = 0; i < vehicleIds.size(); ++i) {
            sql += i ? ", ?" : "?";
            args.emplace_back(vehicleIds[i]);
        }
        sql += ") ";
        if (auto cat = param::optInteger(req, "categoryId")) { sql += "AND p.category_id = ? "; args.emplace_back(*cat); }
        if (param::flag(req, "inStock")) sql += "AND p.quantity > 0 ";
        sql += "ORDER BY c.name, p.name, p.price";

        // Statement::rowToJson zwraca obiekt - uzupełniamy go o listę zamienników
        Json parts = Json::array();
        Statement st = db_.queryV(sql, args);
        std::vector<Json> rows;
        std::vector<long long> ids;
        while (st.step()) {
            rows.push_back(st.rowToJson());
            ids.push_back(st.getInt(0));
        }
        for (size_t i = 0; i < rows.size(); ++i) {
            rows[i]["substitutes"] = substitutesOf(ids[i]);
            parts.push(std::move(rows[i]));
        }
        result["parts"] = parts;
        return result;
    });
}
