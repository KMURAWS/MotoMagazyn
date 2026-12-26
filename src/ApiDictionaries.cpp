// ApiDictionaries.cpp - słowniki: kategorie, producenci, pojazdy, wzorce VIN i kody WMI
#include "Api.h"
#include "VinDecoder.h"

using http::HttpError;
using http::Request;
using http::Response;

namespace {

Json ok() {
    Json j = Json::object();
    j["ok"] = true;
    return j;
}

std::string readWmi(const Request& req) {
    std::string wmi = VinDecoder::normalize(param::str(req, "wmi", 3, true));
    if (wmi.size() != 3) throw HttpError(400, "Kod WMI musi mieć 3 znaki");
    for (char c : wmi)
        if (VinDecoder::transliterate(c) < 0) throw HttpError(400, "Kod WMI zawiera niedozwolone znaki");
    return wmi;
}

std::string readPattern(const Request& req) {
    std::string p = VinDecoder::normalize(param::str(req, "vdsPattern", 6, true));
    for (char c : p)
        if (c != '*' && VinDecoder::transliterate(c) < 0)
            throw HttpError(400, "Wzorzec VDS może zawierać znaki VIN oraz '*'");
    return p;
}

}  // namespace

void Api::registerDictionaryRoutes() {
    // ----------------------------------------------------------- kategorie
    add("GET", "/api/categories", Access::Employee, [this](const Request&, Response&, const User*) {
        return db_.queryJson(
            "SELECT c.id, c.name, (SELECT COUNT(*) FROM products p WHERE p.category_id = c.id) AS products "
            "FROM categories c ORDER BY c.name");
    });
    add("POST", "/api/categories", Access::Admin, [this](const Request& req, Response& res, const User*) {
        db_.run("INSERT INTO categories(name) VALUES (?)", param::str(req, "name", 100, true));
        res.status = 201;
        return ok();
    });
    add("PUT", "/api/categories/:id", Access::Admin, [this](const Request& req, Response&, const User*) {
        db_.run("UPDATE categories SET name = ? WHERE id = ?", param::str(req, "name", 100, true), param::pathId(req));
        return ok();
    });
    add("DELETE", "/api/categories/:id", Access::Admin, [this](const Request& req, Response&, const User*) {
        db_.run("DELETE FROM categories WHERE id = ?", param::pathId(req));
        return ok();
    });

    // ----------------------------------------------------------- producenci części
    add("GET", "/api/manufacturers", Access::Employee, [this](const Request&, Response&, const User*) {
        return db_.queryJson(
            "SELECT m.id, m.name, m.country, (SELECT COUNT(*) FROM products p WHERE p.manufacturer_id = m.id) "
            "AS products FROM manufacturers m ORDER BY m.name");
    });
    add("POST", "/api/manufacturers", Access::Admin, [this](const Request& req, Response& res, const User*) {
        db_.run("INSERT INTO manufacturers(name, country) VALUES (?, ?)", param::str(req, "name", 100, true),
                param::str(req, "country", 60, false));
        res.status = 201;
        return ok();
    });
    add("PUT", "/api/manufacturers/:id", Access::Admin, [this](const Request& req, Response&, const User*) {
        db_.run("UPDATE manufacturers SET name = ?, country = ? WHERE id = ?", param::str(req, "name", 100, true),
                param::str(req, "country", 60, false), param::pathId(req));
        return ok();
    });
    add("DELETE", "/api/manufacturers/:id", Access::Admin, [this](const Request& req, Response&, const User*) {
        db_.run("DELETE FROM manufacturers WHERE id = ?", param::pathId(req));
        return ok();
    });

    // ----------------------------------------------------------- pojazdy i wzorce VIN
    add("GET", "/api/vehicles", Access::Employee, [this](const Request&, Response&, const User*) {
        Json list = db_.queryJson(
            "SELECT v.id, v.make, v.model, v.generation, v.engine, v.fuel, v.year_from AS yearFrom, "
            "v.year_to AS yearTo, (SELECT COUNT(*) FROM product_vehicles pv WHERE pv.vehicle_id = v.id) AS parts "
            "FROM vehicles v ORDER BY v.make, v.model, v.year_from");
        Json patterns = db_.queryJson(
            "SELECT id, vehicle_id AS vehicleId, wmi, vds_pattern AS vdsPattern FROM vin_patterns ORDER BY id");
        Json result = Json::object();
        result["vehicles"] = list;
        result["patterns"] = patterns;
        return result;
    });
    add("POST", "/api/vehicles", Access::Admin, [this](const Request& req, Response& res, const User*) {
        std::string make = param::str(req, "make", 60, true);
        std::string model = param::str(req, "model", 60, true);
        std::string generation = param::str(req, "generation", 40, false);
        std::string engine = param::str(req, "engine", 80, false);
        std::string fuel = param::str(req, "fuel", 30, false);
        long long yearFrom = param::integer(req, "yearFrom", 1950, 2100);
        std::optional<long long> yearTo = param::optInteger(req, "yearTo");
        if (yearTo && *yearTo < yearFrom) throw HttpError(400, "Rok zakończenia produkcji jest wcześniejszy niż rok rozpoczęcia");

        Transaction tx(db_);
        db_.run("INSERT INTO vehicles(make, model, generation, engine, fuel, year_from, year_to) "
                "VALUES (?, ?, ?, ?, ?, ?, ?)", make, model, generation, engine, fuel, yearFrom, yearTo);
        long long id = db_.lastInsertId();
        if (!param::str(req, "wmi", 3, false).empty())
            db_.run("INSERT INTO vin_patterns(wmi, vds_pattern, vehicle_id) VALUES (?, ?, ?)", readWmi(req),
                    readPattern(req), id);
        tx.commit();
        res.status = 201;
        Json j = Json::object();
        j["id"] = id;
        return j;
    });
    add("DELETE", "/api/vehicles/:id", Access::Admin, [this](const Request& req, Response&, const User*) {
        db_.run("DELETE FROM vehicles WHERE id = ?", param::pathId(req));
        return ok();
    });
    add("POST", "/api/vehicles/:id/patterns", Access::Admin, [this](const Request& req, Response& res, const User*) {
        db_.run("INSERT INTO vin_patterns(wmi, vds_pattern, vehicle_id) VALUES (?, ?, ?)", readWmi(req),
                readPattern(req), param::pathId(req));
        res.status = 201;
        return ok();
    });
    add("DELETE", "/api/vin-patterns/:id", Access::Admin, [this](const Request& req, Response&, const User*) {
        db_.run("DELETE FROM vin_patterns WHERE id = ?", param::pathId(req));
        return ok();
    });

    // ----------------------------------------------------------- kody producentów WMI
    add("GET", "/api/wmi", Access::Employee, [this](const Request&, Response&, const User*) {
        return db_.queryJson("SELECT wmi, make, description FROM wmi_codes ORDER BY make, wmi");
    });
    add("POST", "/api/wmi", Access::Admin, [this](const Request& req, Response& res, const User*) {
        db_.run("INSERT OR REPLACE INTO wmi_codes(wmi, make, description) VALUES (?, ?, ?)", readWmi(req),
                param::str(req, "make", 60, true), param::str(req, "description", 150, false));
        res.status = 201;
        return ok();
    });
    add("DELETE", "/api/wmi/:wmi", Access::Admin, [this](const Request& req, Response&, const User*) {
        db_.run("DELETE FROM wmi_codes WHERE wmi = ?", VinDecoder::normalize(req.params.at("wmi")));
        return ok();
    });
}
