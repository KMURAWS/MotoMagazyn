// ApiProducts.cpp - moduł zarządzania asortymentem, zamiennikami i stanami magazynowymi
#include <map>
#include <vector>

#include "Api.h"

using http::HttpError;
using http::Request;
using http::Response;

namespace {

// Wspólna część zapytania o listę produktów
const char* kProductSelect =
    "SELECT p.id, p.catalog_number AS catalogNumber, p.name, p.category_id AS categoryId, "
    "c.name AS category, p.manufacturer_id AS manufacturerId, m.name AS manufacturer, p.price, "
    "p.quantity, p.min_quantity AS minQuantity, p.location, "
    "CASE WHEN p.quantity <= p.min_quantity THEN 1 ELSE 0 END AS lowStock, "
    "(SELECT COUNT(*) FROM product_substitutes ps WHERE ps.product_id = p.id) AS substitutesCount, "
    "(SELECT COALESCE(SUM(s.quantity), 0) FROM product_substitutes ps "
    "   JOIN products s ON s.id = ps.substitute_id WHERE ps.product_id = p.id) AS substitutesQuantity "
    "FROM products p "
    "LEFT JOIN categories c ON c.id = p.category_id "
    "LEFT JOIN manufacturers m ON m.id = p.manufacturer_id ";

// Zabezpieczenie znaków specjalnych operatora LIKE
std::string likePattern(const std::string& text) {
    std::string out = "%";
    for (char c : text) {
        if (c == '%' || c == '_' || c == '\\') out += '\\';
        out += c;
    }
    return out + "%";
}

std::string withoutSpaces(std::string s) {
    std::string out;
    for (char c : s)
        if (c != ' ' && c != '-' && c != '/' && c != '.') out += c;
    return out;
}

struct ProductForm {
    std::string catalogNumber, name, location, description;
    std::optional<long long> categoryId, manufacturerId;
    double price = 0;
    long long minQuantity = 0;
};

ProductForm readProductForm(const Request& req) {
    ProductForm f;
    f.catalogNumber = param::str(req, "catalogNumber", 64, true);
    f.name = param::str(req, "name", 200, true);
    f.categoryId = param::optInteger(req, "categoryId");
    f.manufacturerId = param::optInteger(req, "manufacturerId");
    f.price = param::number(req, "price", 0, 1000000);
    f.minQuantity = param::integer(req, "minQuantity", 0, 1000000);
    f.location = param::str(req, "location", 50, false);
    f.description = param::str(req, "description", 2000, false);
    return f;
}

}  // namespace

Json Api::substitutesOf(long long productId) {
    return db_.queryJson(
        "SELECT s.id, s.catalog_number AS catalogNumber, s.name, m.name AS manufacturer, s.price, "
        "s.quantity FROM product_substitutes ps JOIN products s ON s.id = ps.substitute_id "
        "LEFT JOIN manufacturers m ON m.id = s.manufacturer_id WHERE ps.product_id = ? "
        "ORDER BY s.quantity DESC, s.price",
        productId);
}

Json Api::productDetails(long long id) {
    Json p = db_.queryOneJson(std::string(kProductSelect) + "WHERE p.id = ?", id);
    if (p.isNull()) throw HttpError(404, "Nie znaleziono produktu");
    Json extra = db_.queryOneJson(
        "SELECT description, created_at AS createdAt, updated_at AS updatedAt FROM products WHERE id = ?", id);
    p["description"] = extra["description"];
    p["createdAt"] = extra["createdAt"];
    p["updatedAt"] = extra["updatedAt"];
    p["vehicles"] = db_.queryJson(
        "SELECT v.id, v.make, v.model, v.generation, v.engine, v.fuel, v.year_from AS yearFrom, "
        "v.year_to AS yearTo FROM product_vehicles pv JOIN vehicles v ON v.id = pv.vehicle_id "
        "WHERE pv.product_id = ? ORDER BY v.make, v.model", id);
    p["substitutes"] = substitutesOf(id);
    p["movements"] = db_.queryJson(
        "SELECT sm.id, sm.change, sm.quantity_after AS quantityAfter, sm.reason, sm.created_at AS createdAt, "
        "COALESCE(u.full_name, '(usunięty)') AS user FROM stock_movements sm "
        "LEFT JOIN users u ON u.id = sm.user_id WHERE sm.product_id = ? ORDER BY sm.created_at DESC, sm.id DESC LIMIT 30", id);
    return p;
}

void Api::registerProductRoutes() {
    // Lista produktów z wyszukiwaniem, filtrami, sortowaniem i stronicowaniem
    add("GET", "/api/products", Access::Employee, [this](const Request& req, Response&, const User*) {
        std::string where = "WHERE 1 = 1 ";
        std::vector<DbValue> args;

        std::string q = param::str(req, "q", 100, false);
        if (!q.empty()) {
            where += "AND (p.name LIKE ? ESCAPE '\\' OR p.catalog_number LIKE ? ESCAPE '\\' "
                     "OR p.description LIKE ? ESCAPE '\\' OR m.name LIKE ? ESCAPE '\\' "
                     "OR REPLACE(REPLACE(REPLACE(REPLACE(p.catalog_number, ' ', ''), '-', ''), '/', ''), '.', '') "
                     "LIKE ? ESCAPE '\\') ";
            std::string like = likePattern(q);
            for (int i = 0; i < 4; ++i) args.emplace_back(like);
            args.emplace_back(likePattern(withoutSpaces(q)));
        }
        if (auto v = param::optInteger(req, "categoryId")) { where += "AND p.category_id = ? "; args.emplace_back(*v); }
        if (auto v = param::optInteger(req, "manufacturerId")) { where += "AND p.manufacturer_id = ? "; args.emplace_back(*v); }
        if (auto v = param::optInteger(req, "vehicleId")) {
            where += "AND p.id IN (SELECT product_id FROM product_vehicles WHERE vehicle_id = ?) ";
            args.emplace_back(*v);
        }
        if (auto v = param::optNumber(req, "priceMin")) { where += "AND p.price >= ? "; args.emplace_back(*v); }
        if (auto v = param::optNumber(req, "priceMax")) { where += "AND p.price <= ? "; args.emplace_back(*v); }
        if (param::flag(req, "inStock")) where += "AND p.quantity > 0 ";
        if (param::flag(req, "lowStock")) where += "AND p.quantity <= p.min_quantity ";

        // Sortowanie wyłącznie po dozwolonych kolumnach (brak możliwości wstrzyknięcia SQL)
        static const std::map<std::string, std::string> sorts = {
            {"name", "p.name, p.catalog_number"}, {"name_desc", "p.name DESC"},
            {"price", "p.price"}, {"price_desc", "p.price DESC"},
            {"quantity", "p.quantity"}, {"quantity_desc", "p.quantity DESC"},
            {"catalog", "p.catalog_number"}, {"newest", "p.id DESC"}};
        auto sortIt = sorts.find(req.get("sort", "name"));
        std::string orderBy = sortIt != sorts.end() ? sortIt->second : "p.name";

        long long pageSize = req.has("pageSize") ? param::integer(req, "pageSize", 1, 100) : 20;
        long long page = req.has("page") ? param::integer(req, "page", 1, 100000) : 1;

        Json result = Json::object();
        Statement countSt = db_.queryV(
            "SELECT COUNT(*) FROM products p LEFT JOIN manufacturers m ON m.id = p.manufacturer_id " + where, args);
        long long total = countSt.step() ? countSt.getInt(0) : 0;

        std::vector<DbValue> pageArgs = args;
        pageArgs.emplace_back(pageSize);
        pageArgs.emplace_back((page - 1) * pageSize);
        result["items"] = db_.queryJsonV(std::string(kProductSelect) + where + "ORDER BY " + orderBy +
                                             " LIMIT ? OFFSET ?", pageArgs);
        result["total"] = total;
        result["page"] = page;
        result["pageSize"] = pageSize;
        result["pages"] = (total + pageSize - 1) / pageSize;
        return result;
    });

    add("GET", "/api/products/:id", Access::Employee, [this](const Request& req, Response&, const User*) {
        return productDetails(param::pathId(req));
    });

    add("POST", "/api/products", Access::Admin, [this](const Request& req, Response& res, const User* user) {
        ProductForm f = readProductForm(req);
        long long quantity = req.has("quantity") ? param::integer(req, "quantity", 0, 1000000) : 0;
        if (db_.scalar("SELECT COUNT(*) FROM products WHERE catalog_number = ?", f.catalogNumber) > 0)
            throw HttpError(409, "Produkt o numerze katalogowym " + f.catalogNumber + " już istnieje");

        Transaction tx(db_);
        db_.run("INSERT INTO products(catalog_number, name, category_id, manufacturer_id, price, quantity, "
                "min_quantity, location, description) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                f.catalogNumber, f.name, f.categoryId, f.manufacturerId, f.price, quantity, f.minQuantity,
                f.location, f.description);
        long long id = db_.lastInsertId();
        if (quantity > 0)
            db_.run("INSERT INTO stock_movements(product_id, user_id, change, quantity_after, reason) "
                    "VALUES (?, ?, ?, ?, 'Stan początkowy')", id, user->id, quantity, quantity);
        tx.commit();
        res.status = 201;
        return productDetails(id);
    });

    add("PUT", "/api/products/:id", Access::Admin, [this](const Request& req, Response&, const User*) {
        long long id = param::pathId(req);
        ProductForm f = readProductForm(req);
        if (db_.scalar("SELECT COUNT(*) FROM products WHERE catalog_number = ? AND id <> ?", f.catalogNumber, id) > 0)
            throw HttpError(409, "Inny produkt ma już numer katalogowy " + f.catalogNumber);
        // Uwaga: ilość zmienia się wyłącznie przez operacje magazynowe (zachowanie historii)
        db_.run("UPDATE products SET catalog_number = ?, name = ?, category_id = ?, manufacturer_id = ?, "
                "price = ?, min_quantity = ?, location = ?, description = ?, "
                "updated_at = datetime('now', 'localtime') WHERE id = ?",
                f.catalogNumber, f.name, f.categoryId, f.manufacturerId, f.price, f.minQuantity, f.location,
                f.description, id);
        if (db_.changes() == 0) throw HttpError(404, "Nie znaleziono produktu");
        return productDetails(id);
    });

    add("DELETE", "/api/products/:id", Access::Admin, [this](const Request& req, Response&, const User*) {
        db_.run("DELETE FROM products WHERE id = ?", param::pathId(req));
        if (db_.changes() == 0) throw HttpError(404, "Nie znaleziono produktu");
        Json j = Json::object();
        j["ok"] = true;
        return j;
    });

    // Przypisanie części do pojazdów
    add("POST", "/api/products/:id/vehicles", Access::Admin, [this](const Request& req, Response&, const User*) {
        long long id = param::pathId(req);
        long long vehicleId = param::integer(req, "vehicleId", 1, 9000000000000000000LL);
        db_.run("INSERT OR IGNORE INTO product_vehicles(product_id, vehicle_id) VALUES (?, ?)", id, vehicleId);
        return productDetails(id);
    });

    add("DELETE", "/api/products/:id/vehicles/:vehicleId", Access::Admin,
        [this](const Request& req, Response&, const User*) {
            long long id = param::pathId(req);
            db_.run("DELETE FROM product_vehicles WHERE product_id = ? AND vehicle_id = ?", id,
                    param::pathId(req, "vehicleId"));
            return productDetails(id);
        });

    // Zamienniki (relacja symetryczna)
    add("POST", "/api/products/:id/substitutes", Access::Admin, [this](const Request& req, Response&, const User*) {
        long long id = param::pathId(req);
        long long subId = param::integer(req, "substituteId", 1, 9000000000000000000LL);
        if (subId == id) throw HttpError(400, "Produkt nie może być zamiennikiem samego siebie");
        if (db_.scalar("SELECT COUNT(*) FROM products WHERE id = ?", subId) == 0)
            throw HttpError(404, "Nie znaleziono produktu-zamiennika");
        Transaction tx(db_);
        db_.run("INSERT OR IGNORE INTO product_substitutes(product_id, substitute_id) VALUES (?, ?)", id, subId);
        db_.run("INSERT OR IGNORE INTO product_substitutes(product_id, substitute_id) VALUES (?, ?)", subId, id);
        tx.commit();
        return productDetails(id);
    });

    add("DELETE", "/api/products/:id/substitutes/:substituteId", Access::Admin,
        [this](const Request& req, Response&, const User*) {
            long long id = param::pathId(req);
            long long subId = param::pathId(req, "substituteId");
            db_.run("DELETE FROM product_substitutes WHERE (product_id = ? AND substitute_id = ?) "
                    "OR (product_id = ? AND substitute_id = ?)", id, subId, subId, id);
            return productDetails(id);
        });
}

void Api::registerStockRoutes() {
    // Przyjęcie (+) lub wydanie (-) towaru
    add("POST", "/api/products/:id/stock", Access::Employee, [this](const Request& req, Response&, const User* user) {
        long long id = param::pathId(req);
        long long change = param::integer(req, "change", -1000000, 1000000);
        std::string reason = param::str(req, "reason", 200, true);
        if (change == 0) throw HttpError(400, "Zmiana ilości nie może wynosić 0");

        Transaction tx(db_);
        Statement st = db_.query("SELECT quantity FROM products WHERE id = ?", id);
        if (!st.step()) throw HttpError(404, "Nie znaleziono produktu");
        long long current = st.getInt(0);
        long long after = current + change;
        if (after < 0)
            throw HttpError(400, "Niewystarczający stan magazynowy (dostępne: " + std::to_string(current) + " szt.)");

        db_.run("UPDATE products SET quantity = ?, updated_at = datetime('now', 'localtime') WHERE id = ?", after, id);
        db_.run("INSERT INTO stock_movements(product_id, user_id, change, quantity_after, reason) VALUES (?, ?, ?, ?, ?)",
                id, user->id, change, after, reason);
        tx.commit();
        return productDetails(id);
    });

    add("GET", "/api/movements", Access::Employee, [this](const Request& req, Response&, const User*) {
        long long limit = req.has("limit") ? param::integer(req, "limit", 1, 500) : 100;
        return db_.queryJson(
            "SELECT sm.id, sm.product_id AS productId, p.catalog_number AS catalogNumber, p.name, sm.change, "
            "sm.quantity_after AS quantityAfter, sm.reason, sm.created_at AS createdAt, "
            "COALESCE(u.full_name, '(usunięty)') AS user FROM stock_movements sm "
            "JOIN products p ON p.id = sm.product_id LEFT JOIN users u ON u.id = sm.user_id "
            "ORDER BY sm.created_at DESC, sm.id DESC LIMIT ?", limit);
    });

    // Dane do wykresów: struktura magazynu wg kategorii oraz sprzedaż i dostawy w ujęciu miesięcznym
    add("GET", "/api/analytics", Access::Employee, [this](const Request& req, Response&, const User*) {
        Json j = Json::object();
        j["byCategory"] = db_.queryJson(
            "SELECT COALESCE(c.name, 'Bez kategorii') AS category, c.id AS categoryId, COUNT(p.id) AS items, "
            "COALESCE(SUM(p.quantity), 0) AS units, COALESCE(SUM(p.price * p.quantity), 0.0) AS value "
            "FROM products p LEFT JOIN categories c ON c.id = p.category_id "
            "GROUP BY c.id ORDER BY value DESC");

        long long months = req.has("months") ? param::integer(req, "months", 1, 24) : 12;
        std::string filter;
        std::vector<DbValue> args;
        args.emplace_back("-" + std::to_string(months - 1) + " months");
        if (auto cat = param::optInteger(req, "categoryId")) {
            filter = "AND p.category_id = ? ";
            args.emplace_back(*cat);
        }
        j["monthly"] = db_.queryJsonV(
            "SELECT strftime('%Y-%m', sm.created_at) AS month, "
            "SUM(CASE WHEN sm.reason = 'Sprzedaż' THEN -sm.change ELSE 0 END) AS soldUnits, "
            "SUM(CASE WHEN sm.reason = 'Sprzedaż' THEN -sm.change * p.price ELSE 0 END) AS revenue, "
            "SUM(CASE WHEN sm.change > 0 AND sm.reason <> 'Stan początkowy' THEN sm.change ELSE 0 END) AS deliveredUnits "
            "FROM stock_movements sm JOIN products p ON p.id = sm.product_id "
            "WHERE sm.created_at >= date('now', 'localtime', 'start of month', ?) " + filter +
            "GROUP BY month ORDER BY month", args);
        j["topProducts"] = db_.queryJson(
            "SELECT p.id, p.catalog_number AS catalogNumber, p.name, SUM(-sm.change) AS soldUnits "
            "FROM stock_movements sm JOIN products p ON p.id = sm.product_id "
            "WHERE sm.reason = 'Sprzedaż' AND sm.created_at >= date('now', 'localtime', '-90 days') "
            "GROUP BY p.id ORDER BY soldUnits DESC LIMIT 8");
        return j;
    });

    // Podsumowanie na pulpit
    add("GET", "/api/stats", Access::Employee, [this](const Request&, Response&, const User*) {
        Json j = Json::object();
        j["products"] = db_.scalar("SELECT COUNT(*) FROM products");
        j["units"] = db_.scalar("SELECT COALESCE(SUM(quantity), 0) FROM products");
        j["lowStock"] = db_.scalar("SELECT COUNT(*) FROM products WHERE quantity <= min_quantity");
        j["outOfStock"] = db_.scalar("SELECT COUNT(*) FROM products WHERE quantity = 0");
        j["vehicles"] = db_.scalar("SELECT COUNT(*) FROM vehicles");
        Statement st = db_.query("SELECT COALESCE(SUM(price * quantity), 0) FROM products");
        j["stockValue"] = st.step() ? st.getDouble(0) : 0.0;
        j["lowStockItems"] = db_.queryJson(std::string(kProductSelect) +
                                           "WHERE p.quantity <= p.min_quantity ORDER BY p.quantity, p.name LIMIT 10");
        j["recentMovements"] = db_.queryJson(
            "SELECT sm.id, sm.product_id AS productId, p.name, p.catalog_number AS catalogNumber, sm.change, "
            "sm.reason, sm.created_at AS createdAt, COALESCE(u.full_name, '(usunięty)') AS user "
            "FROM stock_movements sm JOIN products p ON p.id = sm.product_id "
            "LEFT JOIN users u ON u.id = sm.user_id ORDER BY sm.created_at DESC, sm.id DESC LIMIT 8");
        return j;
    });
}
