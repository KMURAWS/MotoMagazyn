// Schema.cpp - definicja bazy danych (SQLite) oraz dane przykładowe
#include "Schema.h"

#include "Security.h"

#include <algorithm>
#include <ctime>
#include <string>
#include <vector>

namespace schema {

void create(Database& db) {
    db.exec(R"SQL(
CREATE TABLE IF NOT EXISTS users (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    login           TEXT    NOT NULL UNIQUE,
    full_name       TEXT    NOT NULL,
    password_hash   TEXT    NOT NULL,
    role            TEXT    NOT NULL CHECK (role IN ('admin', 'pracownik')),
    active          INTEGER NOT NULL DEFAULT 1,
    failed_attempts INTEGER NOT NULL DEFAULT 0,
    locked_until    INTEGER NOT NULL DEFAULT 0,
    created_at      TEXT    NOT NULL DEFAULT (datetime('now', 'localtime'))
);

CREATE TABLE IF NOT EXISTS sessions (
    token_hash  TEXT    PRIMARY KEY,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    expires_at  INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS categories (
    id    INTEGER PRIMARY KEY AUTOINCREMENT,
    name  TEXT NOT NULL UNIQUE
);

CREATE TABLE IF NOT EXISTS manufacturers (
    id       INTEGER PRIMARY KEY AUTOINCREMENT,
    name     TEXT NOT NULL UNIQUE,
    country  TEXT NOT NULL DEFAULT ''
);

CREATE TABLE IF NOT EXISTS products (
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    catalog_number   TEXT    NOT NULL UNIQUE,
    name             TEXT    NOT NULL,
    category_id      INTEGER REFERENCES categories(id) ON DELETE SET NULL,
    manufacturer_id  INTEGER REFERENCES manufacturers(id) ON DELETE SET NULL,
    price            REAL    NOT NULL DEFAULT 0 CHECK (price >= 0),
    quantity         INTEGER NOT NULL DEFAULT 0 CHECK (quantity >= 0),
    min_quantity     INTEGER NOT NULL DEFAULT 0 CHECK (min_quantity >= 0),
    location         TEXT    NOT NULL DEFAULT '',
    description      TEXT    NOT NULL DEFAULT '',
    created_at       TEXT    NOT NULL DEFAULT (datetime('now', 'localtime')),
    updated_at       TEXT    NOT NULL DEFAULT (datetime('now', 'localtime'))
);

CREATE TABLE IF NOT EXISTS vehicles (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    make       TEXT    NOT NULL,
    model      TEXT    NOT NULL,
    generation TEXT    NOT NULL DEFAULT '',
    engine     TEXT    NOT NULL DEFAULT '',
    fuel       TEXT    NOT NULL DEFAULT '',
    year_from  INTEGER NOT NULL,
    year_to    INTEGER
);

-- Słownik kodów producentów (pozycje 1-3 numeru VIN)
CREATE TABLE IF NOT EXISTS wmi_codes (
    wmi          TEXT PRIMARY KEY,
    make         TEXT NOT NULL,
    description  TEXT NOT NULL DEFAULT ''
);

-- Wzorce VDS (pozycje 4-9 numeru VIN) przypisane do modeli pojazdów; '*' = dowolny znak
CREATE TABLE IF NOT EXISTS vin_patterns (
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    wmi          TEXT    NOT NULL,
    vds_pattern  TEXT    NOT NULL,
    vehicle_id   INTEGER NOT NULL REFERENCES vehicles(id) ON DELETE CASCADE,
    UNIQUE (wmi, vds_pattern, vehicle_id)
);

-- Kompatybilność części z pojazdami (relacja wiele-do-wielu)
CREATE TABLE IF NOT EXISTS product_vehicles (
    product_id  INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
    vehicle_id  INTEGER NOT NULL REFERENCES vehicles(id) ON DELETE CASCADE,
    PRIMARY KEY (product_id, vehicle_id)
);

-- Zamienniki: para (product_id, substitute_id) zapisywana w obu kierunkach
CREATE TABLE IF NOT EXISTS product_substitutes (
    product_id     INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
    substitute_id  INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
    PRIMARY KEY (product_id, substitute_id),
    CHECK (product_id <> substitute_id)
);

-- Historia zmian stanów magazynowych
CREATE TABLE IF NOT EXISTS stock_movements (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    product_id  INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
    user_id     INTEGER REFERENCES users(id) ON DELETE SET NULL,
    change      INTEGER NOT NULL,
    quantity_after INTEGER NOT NULL,
    reason      TEXT    NOT NULL,
    created_at  TEXT    NOT NULL DEFAULT (datetime('now', 'localtime'))
);

-- Indeksy przyspieszające wyszukiwanie
CREATE INDEX IF NOT EXISTS idx_products_name         ON products(name);
CREATE INDEX IF NOT EXISTS idx_products_category     ON products(category_id);
CREATE INDEX IF NOT EXISTS idx_products_manufacturer ON products(manufacturer_id);
CREATE INDEX IF NOT EXISTS idx_product_vehicles_veh  ON product_vehicles(vehicle_id);
CREATE INDEX IF NOT EXISTS idx_vin_patterns_wmi      ON vin_patterns(wmi);
CREATE INDEX IF NOT EXISTS idx_movements_product     ON stock_movements(product_id);
CREATE INDEX IF NOT EXISTS idx_movements_date        ON stock_movements(created_at);
CREATE INDEX IF NOT EXISTS idx_sessions_user         ON sessions(user_id);
)SQL");
}

namespace {

struct DemoVehicle {
    const char* make; const char* model; const char* generation; const char* engine;
    const char* fuel; int yearFrom; int yearTo; const char* wmi; const char* pattern;
};

struct DemoProduct {
    const char* catalog; const char* name; int category; int manufacturer; double price;
    int quantity; int minQuantity; const char* location; const char* description;
    std::vector<int> vehicles;
};

// Prosty, deterministyczny generator liczb pseudolosowych (te same dane przy każdym uruchomieniu)
class DemoRandom {
public:
    int next(int n) {
        state_ = state_ * 1103515245u + 12345u;
        return n > 0 ? static_cast<int>((state_ >> 16) % static_cast<unsigned>(n)) : 0;
    }
private:
    unsigned state_ = 20251001u;
};

DemoRandom g_random;

struct HistoryEvent {
    int daysAgo;
    int hour;
    long long change;
    const char* reason;
    long long userId;
};

// Generuje historię sprzedaży i dostaw z ostatnich 12 miesięcy tak, aby końcowy stan
// był równy zadanej ilości. Historia budowana jest "od końca" (od dziś wstecz).
// Sezonowość popytu: mnożnik sprzedaży dla kategorii w danym miesiącu (0 = styczeń)
double seasonFactor(int category, int month) {
    bool winter = month >= 10 || month <= 1;          // listopad - luty
    bool autumnWinter = month >= 9 || month <= 1;     // październik - luty
    bool spring = month >= 2 && month <= 4;           // marzec - maj
    switch (category) {
        case 7: return winter ? 2.6 : 0.8;                          // akumulatory
        case 8: case 9: return autumnWinter ? 2.0 : 0.8;            // wycieraczki, oświetlenie
        case 1: case 6: return spring ? 1.9 : (month == 8 ? 1.4 : 1.0);  // filtry, oleje - sezon przeglądów
        case 2: case 5: return (month >= 3 && month <= 6) ? 1.6 : 1.0;   // hamulce, zawieszenie
        default: return 1.0;
    }
}

int monthOfDaysAgo(int daysAgo) {
    std::time_t t = std::time(nullptr) - static_cast<std::time_t>(daysAgo) * 86400;
    std::tm tmValue{};
#ifdef _WIN32
    localtime_s(&tmValue, &t);
#else
    localtime_r(&t, &tmValue);
#endif
    return tmValue.tm_mon;
}

void generateHistory(Database& db, long long productId, long long finalQuantity, long long minQuantity,
                     double price, int category) {
    std::vector<HistoryEvent> events;
    long long q = finalQuantity;
    const long long target = std::max<long long>(minQuantity * 3, 8);
    const int maxStep = price > 300 ? 24 : (price > 100 ? 12 : 6);

    for (int day = 1 + g_random.next(3); day <= 360;
         day += std::max(1, static_cast<int>((1 + g_random.next(maxStep)) / seasonFactor(category, monthOfDaysAgo(day))))) {
        int hour = 8 + g_random.next(9);  // godziny otwarcia sklepu 8-17
        // Cofając się w czasie: dostawa zmniejsza stan "sprzed", sprzedaż go zwiększa
        if (q > target && g_random.next(10) < 6) {
            long long k = std::min<long long>(q, 4 + g_random.next(12));
            events.push_back({day, hour, k, "Przyjęcie dostawy", 1});
            q -= k;
        } else {
            long long k = 1 + g_random.next(price > 300 ? 1 : 3);
            const char* reason = g_random.next(25) == 0 ? "Reklamacja / zwrot do dostawcy" : "Sprzedaż";
            events.push_back({day, hour, -k, reason, 2});
            q += k;
        }
    }

    // Stan początkowy sprzed roku, potem zdarzenia w kolejności chronologicznej
    long long running = q;
    db.run("INSERT INTO stock_movements(product_id, user_id, change, quantity_after, reason, created_at) "
           "VALUES (?, 1, ?, ?, 'Stan początkowy', datetime('now', 'localtime', '-365 days', 'start of day', '+8 hours'))",
           productId, q, q);
    for (auto it = events.rbegin(); it != events.rend(); ++it) {
        running += it->change;
        db.run("INSERT INTO stock_movements(product_id, user_id, change, quantity_after, reason, created_at) "
               "VALUES (?, ?, ?, ?, ?, datetime('now', 'localtime', ?, 'start of day', ?, ?))",
               productId, it->userId, it->change, running, it->reason,
               "-" + std::to_string(it->daysAgo) + " days", "+" + std::to_string(it->hour) + " hours",
               "+" + std::to_string(g_random.next(60)) + " minutes");
    }
    db.run("UPDATE products SET quantity = ? WHERE id = ?", running, productId);
}

}  // namespace

Json exportJson(Database& db) {
    Json j = Json::object();
    Statement now = db.query("SELECT datetime('now', 'localtime')");
    j["exportedAt"] = now.step() ? now.getText(0) : "";
    j["users"] = db.queryJson("SELECT id, login, full_name AS fullName, role, active, created_at AS createdAt FROM users");
    j["categories"] = db.queryJson("SELECT id, name FROM categories ORDER BY id");
    j["manufacturers"] = db.queryJson("SELECT id, name, country FROM manufacturers ORDER BY id");
    j["products"] = db.queryJson(
        "SELECT id, catalog_number AS catalogNumber, name, category_id AS categoryId, manufacturer_id AS manufacturerId, "
        "price, quantity, min_quantity AS minQuantity, location, description, created_at AS createdAt, "
        "updated_at AS updatedAt FROM products ORDER BY id");
    j["vehicles"] = db.queryJson(
        "SELECT id, make, model, generation, engine, fuel, year_from AS yearFrom, year_to AS yearTo FROM vehicles ORDER BY id");
    j["vinPatterns"] = db.queryJson("SELECT id, wmi, vds_pattern AS vdsPattern, vehicle_id AS vehicleId FROM vin_patterns ORDER BY id");
    j["wmiCodes"] = db.queryJson("SELECT wmi, make, description FROM wmi_codes ORDER BY wmi");
    j["productVehicles"] = db.queryJson("SELECT product_id AS productId, vehicle_id AS vehicleId FROM product_vehicles");
    j["substitutes"] = db.queryJson("SELECT product_id AS productId, substitute_id AS substituteId FROM product_substitutes");
    j["movements"] = db.queryJson(
        "SELECT id, product_id AS productId, user_id AS userId, change, quantity_after AS quantityAfter, reason, "
        "created_at AS createdAt FROM stock_movements ORDER BY created_at, id");
    return j;
}

bool seedDemoData(Database& db) {
    if (db.scalar("SELECT COUNT(*) FROM users") > 0) return false;

    Transaction tx(db);

    db.run("INSERT INTO users(login, full_name, password_hash, role) VALUES (?, ?, ?, 'admin')",
           "admin", "Administrator systemu", security::hashPassword("admin123"));
    db.run("INSERT INTO users(login, full_name, password_hash, role) VALUES (?, ?, ?, 'pracownik')",
           "pracownik", "Jan Kowalski", security::hashPassword("pracownik123"));

    const char* categories[] = {"Filtry", "Układ hamulcowy", "Układ zapłonowy", "Rozrząd",
                                "Zawieszenie", "Oleje i płyny", "Elektryka", "Wycieraczki",
                                "Oświetlenie"};
    for (const char* c : categories) db.run("INSERT INTO categories(name) VALUES (?)", c);

    const char* manufacturers[][2] = {
        {"Bosch", "Niemcy"},  {"Mann-Filter", "Niemcy"}, {"Filtron", "Polska"},
        {"TRW", "Niemcy"},    {"Brembo", "Włochy"},      {"ATE", "Niemcy"},
        {"NGK", "Japonia"},   {"Sachs", "Niemcy"},       {"Valeo", "Francja"},
        {"Castrol", "Wielka Brytania"}, {"Varta", "Niemcy"}, {"Philips", "Holandia"},
        {"Gates", "USA"}};
    for (auto& m : manufacturers)
        db.run("INSERT INTO manufacturers(name, country) VALUES (?, ?)", m[0], m[1]);

    const char* wmi[][3] = {
        {"WVW", "Volkswagen", "Volkswagen AG - samochody osobowe"},
        {"WV1", "Volkswagen", "Volkswagen - samochody dostawcze"},
        {"WV2", "Volkswagen", "Volkswagen - busy"},
        {"WAU", "Audi", "Audi AG"},
        {"TRU", "Audi", "Audi Hungaria"},
        {"TMB", "Skoda", "Škoda Auto a.s."},
        {"W0L", "Opel", "Adam Opel AG"},
        {"WF0", "Ford", "Ford-Werke GmbH (Niemcy)"},
        {"WBA", "BMW", "BMW AG"},
        {"VF1", "Renault", "Renault S.A."},
        {"VF3", "Peugeot", "Peugeot S.A."},
        {"VF7", "Citroen", "Citroën"},
        {"ZFA", "Fiat", "Fiat Auto S.p.A."},
        {"SB1", "Toyota", "Toyota Motor Manufacturing UK"},
        {"JTD", "Toyota", "Toyota Motor Corporation (Japonia)"},
        {"VSS", "Seat", "SEAT S.A."},
        {"WDD", "Mercedes-Benz", "Daimler AG - samochody osobowe"},
        {"YV1", "Volvo", "Volvo Cars"},
        {"KMH", "Hyundai", "Hyundai Motor Company"},
        {"U5Y", "Kia", "Kia Slovakia"}};
    for (auto& w : wmi)
        db.run("INSERT INTO wmi_codes(wmi, make, description) VALUES (?, ?, ?)", w[0], w[1], w[2]);

    const DemoVehicle vehicles[] = {
        {"Volkswagen", "Golf", "VII", "1.6 TDI 85 kW", "Diesel", 2012, 2020, "WVW", "***AU*"},
        {"Volkswagen", "Passat", "B8", "2.0 TDI 110 kW", "Diesel", 2014, 2023, "WVW", "***3G*"},
        {"Skoda", "Octavia", "III", "1.6 TDI 81 kW", "Diesel", 2013, 2020, "TMB", "***5E*"},
        {"Skoda", "Fabia", "III", "1.0 MPI 55 kW", "Benzyna", 2014, 2021, "TMB", "***NJ*"},
        {"Audi", "A4", "B8", "2.0 TDI 105 kW", "Diesel", 2008, 2015, "WAU", "***8K*"},
        {"Opel", "Astra", "J", "1.4 Turbo 103 kW", "Benzyna", 2009, 2015, "W0L", "PD****"},
        {"Ford", "Focus", "III", "1.6 TDCi 85 kW", "Diesel", 2010, 2018, "WF0", "***GC*"},
        {"Toyota", "Corolla", "E21", "1.8 Hybrid 90 kW", "Hybryda", 2019, 0, "SB1", "Z*****"},
        {"BMW", "Seria 3", "F30", "320d 135 kW", "Diesel", 2012, 2019, "WBA", "8*****"},
        {"Renault", "Clio", "IV", "1.5 dCi 66 kW", "Diesel", 2012, 2019, "VF1", "*R****"},
        {"Fiat", "Panda", "III", "1.2 8V 51 kW", "Benzyna", 2012, 0, "ZFA", "312***"}};
    for (const auto& v : vehicles) {
        std::optional<long long> yearTo;
        if (v.yearTo) yearTo = v.yearTo;
        db.run("INSERT INTO vehicles(make, model, generation, engine, fuel, year_from, year_to) "
               "VALUES (?, ?, ?, ?, ?, ?, ?)",
               v.make, v.model, v.generation, v.engine, v.fuel, v.yearFrom, yearTo);
        db.run("INSERT INTO vin_patterns(wmi, vds_pattern, vehicle_id) VALUES (?, ?, ?)", v.wmi,
               v.pattern, db.lastInsertId());
    }

    // kategorie: 1 Filtry, 2 Hamulce, 3 Zapłon, 4 Rozrząd, 5 Zawieszenie, 6 Oleje, 7 Elektryka,
    //            8 Wycieraczki, 9 Oświetlenie
    // producenci: 1 Bosch, 2 Mann, 3 Filtron, 4 TRW, 5 Brembo, 6 ATE, 7 NGK, 8 Sachs, 9 Valeo,
    //             10 Castrol, 11 Varta, 12 Philips, 13 Gates
    const DemoProduct products[] = {
        {"HU 6008/1 z", "Filtr oleju", 1, 2, 39.90, 14, 5, "A-01-01", "Wkład filtra oleju, wysokość 115 mm, z uszczelkami", {1, 2, 3}},
        {"F 026 407 157", "Filtr oleju", 1, 1, 36.50, 0, 3, "A-01-02", "Wkład filtra oleju, średnica 65 mm", {1, 2, 3}},
        {"OE 688/4", "Filtr oleju", 1, 3, 29.99, 8, 4, "A-01-03", "Wkład filtra oleju produkcji polskiej", {1, 2, 3}},
        {"C 30 005", "Filtr powietrza", 1, 2, 54.00, 6, 3, "A-02-01", "Filtr powietrza, wkład prostokątny 305 x 175 mm", {1, 3}},
        {"AP 139/2", "Filtr powietrza", 1, 3, 42.90, 2, 3, "A-02-02", "Filtr powietrza, wkład prostokątny", {1, 3}},
        {"CUK 26 009", "Filtr kabinowy z węglem aktywnym", 1, 2, 69.90, 10, 4, "A-03-01", "Filtr przeciwpyłkowy z warstwą węglową", {1, 2, 3, 5}},
        {"GDB1550", "Klocki hamulcowe przód", 2, 4, 159.00, 7, 4, "B-01-01", "Komplet 4 szt., z czujnikiem zużycia, oś przednia", {1, 3}},
        {"P 85 075", "Klocki hamulcowe przód", 2, 5, 189.00, 3, 4, "B-01-02", "Komplet 4 szt., oś przednia", {1, 3}},
        {"09.A428.11", "Tarcza hamulcowa przód 312 mm", 2, 5, 219.00, 4, 2, "B-02-01", "Tarcza wentylowana, 312 x 25 mm, cena za sztukę", {1, 3}},
        {"13.0460-7184.2", "Klocki hamulcowe przód", 2, 6, 149.00, 5, 3, "B-01-03", "Komplet 4 szt., oś przednia", {2}},
        {"BKR6EK", "Świeca zapłonowa", 3, 7, 32.00, 24, 8, "C-01-01", "Świeca dwuelektrodowa, gwint M14", {4, 6, 11}},
        {"FR7DC+", "Świeca zapłonowa Super Plus", 3, 1, 24.90, 0, 8, "C-01-02", "Świeca trójelektrodowa, gwint M14", {4, 6, 11}},
        {"K015578XS", "Zestaw rozrządu z pompą wody", 4, 13, 689.00, 2, 1, "D-01-01", "Pasek, rolki, pompa wody - komplet", {1, 2, 3}},
        {"316 579", "Amortyzator przedni", 5, 8, 279.00, 4, 2, "E-01-01", "Amortyzator gazowy, kolumna McPherson", {1, 3}},
        {"EDGE 5W-30 LL 5L", "Olej silnikowy 5W-30 5 L", 6, 10, 219.00, 18, 6, "F-01-01", "Norma VW 504.00/507.00, longlife", {1, 2, 3, 5}},
        {"E11 574 402 075", "Akumulator 74 Ah 680 A", 7, 11, 459.00, 5, 2, "G-01-01", "Varta Blue Dynamic, prawy plus", {1, 2, 3, 5, 6, 7, 9}},
        {"3 397 007 297", "Wycieraczki Aerotwin komplet", 8, 1, 109.00, 9, 4, "H-01-01", "Komplet 650 + 475 mm, płaskie", {1, 3}},
        {"574 671", "Wycieraczki Silencio komplet", 8, 9, 89.00, 1, 3, "H-01-02", "Komplet 650 + 475 mm", {1, 3}},
        {"12972XVPS2", "Żarówka H7 X-tremeVision", 9, 12, 79.90, 30, 10, "I-01-01", "Komplet 2 szt., 12 V 55 W", {1, 3, 6, 7, 10}},
        {"WK 939/2 z", "Filtr paliwa", 1, 2, 99.00, 3, 2, "A-04-01", "Filtr paliwa do silników Diesla", {7}},
        {"GDB1583", "Klocki hamulcowe przód", 2, 4, 145.00, 6, 3, "B-01-04", "Komplet 4 szt., oś przednia", {7}},
        {"HU 816 x", "Filtr oleju", 1, 2, 44.90, 5, 3, "A-01-04", "Wkład filtra oleju z uszczelkami", {9}},
        {"P 06 075", "Klocki hamulcowe przód", 2, 5, 239.00, 2, 2, "B-01-05", "Komplet 4 szt., oś przednia", {9}},
        {"HU 7019 z", "Filtr oleju", 1, 2, 41.50, 7, 3, "A-01-05", "Wkład filtra oleju", {8}},
        {"W 75/3", "Filtr oleju", 1, 2, 34.90, 4, 3, "A-01-06", "Filtr oleju puszkowy", {10}},
        {"OP 643/2", "Filtr oleju", 1, 3, 22.90, 9, 3, "A-01-07", "Filtr oleju puszkowy", {11}},
    };

    for (const auto& p : products) {
        db.run("INSERT INTO products(catalog_number, name, category_id, manufacturer_id, price, "
               "quantity, min_quantity, location, description) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
               p.catalog, p.name, p.category, p.manufacturer, p.price, p.quantity, p.minQuantity,
               p.location, p.description);
        long long id = db.lastInsertId();
        for (int v : p.vehicles)
            db.run("INSERT INTO product_vehicles(product_id, vehicle_id) VALUES (?, ?)", id, v);
        generateHistory(db, id, p.quantity, p.minQuantity, p.price, p.category);
    }

    // Zamienniki (zapisywane w obu kierunkach)
    const int substitutes[][2] = {{1, 2}, {1, 3}, {2, 3}, {4, 5}, {7, 8}, {11, 12}, {17, 18}};
    for (auto& s : substitutes) {
        db.run("INSERT INTO product_substitutes(product_id, substitute_id) VALUES (?, ?)", s[0], s[1]);
        db.run("INSERT INTO product_substitutes(product_id, substitute_id) VALUES (?, ?)", s[1], s[0]);
    }

    tx.commit();
    return true;
}

}  // namespace schema
