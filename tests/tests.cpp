// tests.cpp - testy jednostkowe i integracyjne aplikacji MotoMagazyn
// Uruchomienie: program "Testy" (lub polecenie ctest). Kod wyjścia 0 = wszystkie testy zaliczone.
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#include "Api.h"
#include "Database.h"
#include "HttpServer.h"
#include "Json.h"
#include "Schema.h"
#include "Security.h"
#include "VinDecoder.h"

#ifdef _WIN32
  #include <windows.h>
#endif

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (cond) { ++g_passed; }                                                     \
        else { ++g_failed; std::cout << "  [BLAD] " << __FILE__ << ":" << __LINE__    \
                                     << "  " #cond "\n"; }                            \
    } while (0)

#define CHECK_EQ(a, b) CHECK((a) == (b))

static void runTest(const std::string& name, const std::function<void()>& fn) {
    int before = g_failed;
    try {
        fn();
    } catch (const std::exception& e) {
        ++g_failed;
        std::cout << "  [WYJATEK] " << e.what() << "\n";
    }
    std::cout << (g_failed == before ? "[ OK ] " : "[FAIL] ") << name << "\n";
}

// ---------------------------------------------------------------- bezpieczeństwo

static void testSha256() {
    using security::sha256;
    using security::toHex;
    CHECK_EQ(toHex(sha256("")), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_EQ(toHex(sha256("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_EQ(toHex(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
             "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK_EQ(toHex(sha256(std::string(1000, 'a'))),
             "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
}

static void testHmacAndPbkdf2() {
    using namespace security;
    // RFC 4231, przypadek testowy 2
    CHECK_EQ(toHex(hmacSha256(toBytes("Jefe"), toBytes("what do ya want for nothing?"))),
             "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    // Wektory testowe PBKDF2-HMAC-SHA256
    CHECK_EQ(toHex(pbkdf2Sha256("password", toBytes("salt"), 1, 32)),
             "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
    CHECK_EQ(toHex(pbkdf2Sha256("password", toBytes("salt"), 2, 32)),
             "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
    CHECK_EQ(toHex(pbkdf2Sha256("password", toBytes("salt"), 4096, 32)),
             "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
}

static void testPasswords() {
    using namespace security;
    std::string h1 = hashPassword("Tajne123");
    std::string h2 = hashPassword("Tajne123");
    CHECK(h1 != h2);  // inna sól => inny zapis
    CHECK(verifyPassword("Tajne123", h1));
    CHECK(!verifyPassword("tajne123", h1));
    CHECK(!verifyPassword("Tajne123", "zly-format"));
    CHECK(checkPasswordStrength("abc").size() > 0);
    CHECK(checkPasswordStrength("abcdefgh").size() > 0);
    CHECK(checkPasswordStrength("abcdefg1").empty());
    CHECK_EQ(generateToken().size(), 64u);
    CHECK(generateToken() != generateToken());
    CHECK(constantTimeEquals("abc", "abc"));
    CHECK(!constantTimeEquals("abc", "abd"));
}

// ---------------------------------------------------------------- VIN

static void testVinValidation() {
    CHECK_EQ(VinDecoder::normalize(" wvw zzz-au "), "WVWZZZAU");
    CHECK(VinDecoder::validate("WVWZZZAUZFW123456").empty());
    CHECK(!VinDecoder::validate("WVWZZZAUZFW12345").empty());   // 16 znaków
    CHECK(!VinDecoder::validate("WVWZZZAUZFW1234567").empty()); // 18 znaków
    CHECK(!VinDecoder::validate("WVWZZZAUZFWI23456").empty());  // litera I
    CHECK(!VinDecoder::validate("WVWZZZAUZFWO23456").empty());  // litera O
    CHECK(!VinDecoder::validate("WVWZZZAUZFW12345#").empty());  // znak specjalny
    CHECK(!VinDecoder::validate("").empty());
}

static void testVinCheckDigit() {
    // Przykładowy VIN z dokumentacji NHTSA - poprawna cyfra kontrolna 'X'
    CHECK_EQ(VinDecoder::computeCheckDigit("1M8GDM9AXKP042788"), 'X');
    CHECK_EQ(VinDecoder::computeCheckDigit("11111111111111111"), '1');
    VinInfo info = VinDecoder::decode("1M8GDM9AXKP042788", 2026);
    CHECK(info.checkDigitValid);
    CHECK_EQ(VinDecoder::computeCheckDigit("TMBAG75EXG0123456"), 'X');
}

static void testVinYearAndRegion() {
    int alt = 0;
    CHECK_EQ(VinDecoder::decodeModelYear('F', 2026, &alt), 2015);
    CHECK_EQ(alt, 1985);
    CHECK_EQ(VinDecoder::decodeModelYear('A', 2026), 2010);
    CHECK_EQ(VinDecoder::decodeModelYear('T', 2026), 2026);
    CHECK_EQ(VinDecoder::decodeModelYear('V', 2026), 2027);  // rok modelowy może wyprzedzać kalendarz
    CHECK_EQ(VinDecoder::decodeModelYear('W', 2026), 1998);
    CHECK_EQ(VinDecoder::decodeModelYear('9', 2026), 2009);
    CHECK_EQ(VinDecoder::decodeModelYear('0', 2026), 0);     // brak kodu roku

    std::string region, country;
    VinDecoder::regionAndCountry("WVW", region, country);
    CHECK_EQ(region, "Europa");
    CHECK_EQ(country, "Niemcy");
    VinDecoder::regionAndCountry("TMB", region, country);
    CHECK_EQ(country, "Czechy");
    VinDecoder::regionAndCountry("SUF", region, country);
    CHECK_EQ(country, "Polska");
    VinDecoder::regionAndCountry("JTD", region, country);
    CHECK_EQ(region, "Azja");
    CHECK_EQ(country, "Japonia");
    VinDecoder::regionAndCountry("1M8", region, country);
    CHECK_EQ(country, "USA");
}

static void testVinDecode() {
    VinInfo i = VinDecoder::decode("wvwzzzauzfw123456", 2026);
    CHECK_EQ(i.vin, "WVWZZZAUZFW123456");
    CHECK_EQ(i.wmi, "WVW");
    CHECK_EQ(i.vds, "ZZZAUZ");
    CHECK_EQ(i.vis, "FW123456");
    CHECK_EQ(i.modelYear, 2015);
    CHECK_EQ(i.plantCode, 'W');
    CHECK_EQ(i.serialNumber, "123456");
    CHECK(VinDecoder::matchesPattern(i.vds, "***AU*"));
    CHECK(!VinDecoder::matchesPattern(i.vds, "***5E*"));
    CHECK(VinDecoder::matchesPattern(i.vds, "ZZZ"));
    CHECK(!VinDecoder::matchesPattern(i.vds, ""));

    bool thrown = false;
    try { VinDecoder::decode("ABC", 2026); } catch (const std::invalid_argument&) { thrown = true; }
    CHECK(thrown);
}

// ---------------------------------------------------------------- HTTP i JSON

static void testHttpHelpers() {
    CHECK_EQ(http::urlDecode("a%20b+c%C5%BC"), "a b c\xC5\xBC");
    auto q = http::parseQuery("x=1&name=Filtr%20oleju&empty=&flag");
    CHECK_EQ(q["x"], "1");
    CHECK_EQ(q["name"], "Filtr oleju");
    CHECK_EQ(q["empty"], "");
    CHECK(q.count("flag") == 1);
    CHECK_EQ(http::splitPath("/api/products/12/").size(), 3u);
    CHECK_EQ(http::mimeType(".JS"), "application/javascript; charset=utf-8");
}

static void testStaticFilesAndRange() {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "motomagazyn_test_web";
    fs::create_directories(dir);
    { std::ofstream f(dir / "plik.txt", std::ios::binary); f << "0123456789"; }
    http::Server server;
    server.setLogging(false);
    server.setStaticDir(dir.string());
    http::Request req;
    req.method = "GET";
    req.path = "/plik.txt";
    auto res = server.handle(req);
    CHECK_EQ(res.status, 200);
    CHECK_EQ(res.body, "0123456789");
    req.headers["range"] = "bytes=2-5";
    res = server.handle(req);
    CHECK_EQ(res.status, 206);
    CHECK_EQ(res.body, "2345");
    req.headers["range"] = "bytes=-3";
    CHECK_EQ(server.handle(req).body, "789");
    req.headers.clear();
    req.path = "/../etc/passwd";
    CHECK_EQ(server.handle(req).status, 400);
    req.path = "/brak.txt";
    CHECK_EQ(server.handle(req).status, 404);
    fs::remove_all(dir);
}

static void testJson() {
    Json j = Json::object();
    j["text"] = "cudzysłów \" i \\ oraz\nnowa linia";
    j["n"] = 42;
    j["d"] = 1.5;
    j["b"] = true;
    j["null"] = nullptr;
    Json arr = Json::array();
    arr.push(1);
    arr.push("a");
    j["arr"] = arr;
    CHECK_EQ(j.dump(),
             "{\"text\":\"cudzysłów \\\" i \\\\ oraz\\nnowa linia\",\"n\":42,\"d\":1.5,\"b\":true,"
             "\"null\":null,\"arr\":[1,\"a\"]}");
}

// ---------------------------------------------------------------- testy integracyjne API

struct TestClient {
    http::Server& server;
    std::string cookie;

    http::Response call(const std::string& method, const std::string& url, const std::string& form = "") {
        http::Request req;
        req.method = method;
        size_t q = url.find('?');
        req.path = url.substr(0, q);
        if (q != std::string::npos) req.query = http::parseQuery(url.substr(q + 1));
        req.form = http::parseQuery(form);
        req.headers["x-requested-with"] = "MotoMagazyn";
        if (!cookie.empty()) req.headers["cookie"] = cookie;
        http::Response res = server.handle(req);
        for (auto& h : res.headers)
            if (h.first == "Set-Cookie") cookie = h.second.substr(0, h.second.find(';'));
        return res;
    }
    bool contains(const http::Response& r, const std::string& text) {
        return r.body.find(text) != std::string::npos;
    }
};

static void testApiIntegration() {
    Database db(":memory:");
    schema::create(db);
    CHECK(schema::seedDemoData(db));
    CHECK(!schema::seedDemoData(db));  // drugie wywołanie nie dubluje danych

    http::Server server;
    server.setLogging(false);
    Api api(db, server);
    api.registerRoutes();
    TestClient c{server, ""};

    // Brak sesji => 401
    CHECK_EQ(c.call("GET", "/api/products").status, 401);
    // Błędne hasło
    CHECK_EQ(c.call("POST", "/api/login", "login=pracownik&password=zle").status, 401);
    // Logowanie pracownika
    auto r = c.call("POST", "/api/login", "login=pracownik&password=pracownik123");
    CHECK_EQ(r.status, 200);
    CHECK(c.contains(r, "\"role\":\"pracownik\""));
    CHECK(!c.cookie.empty());

    // Pracownik widzi produkty, ale nie może ich dodawać
    r = c.call("GET", "/api/products?q=filtr%20oleju&pageSize=50");
    CHECK_EQ(r.status, 200);
    CHECK(c.contains(r, "HU 6008/1 z"));
    r = c.call("GET", "/api/products?q=HU60081z");  // wyszukiwanie bez spacji i ukośników
    CHECK(c.contains(r, "HU 6008/1 z"));
    CHECK_EQ(c.call("POST", "/api/products", "catalogNumber=X1&name=Test&price=1&minQuantity=0").status, 403);
    CHECK_EQ(c.call("GET", "/api/users").status, 403);

    // Ruch magazynowy: wydanie większej ilości niż stan => błąd
    CHECK_EQ(c.call("POST", "/api/products/5/stock", "change=-100&reason=Sprzedaz").status, 400);
    r = c.call("POST", "/api/products/5/stock", "change=-1&reason=Sprzedaz");
    CHECK_EQ(r.status, 200);
    CHECK(c.contains(r, "\"quantity\":1"));

    // Wyszukiwanie po VIN: Golf VII 2015
    r = c.call("GET", "/api/vin/WVWZZZAUZFW123456");
    CHECK_EQ(r.status, 200);
    CHECK(c.contains(r, "\"matchType\":\"vin\""));
    CHECK(c.contains(r, "\"model\":\"Golf\""));
    CHECK(c.contains(r, "GDB1550"));
    CHECK(!c.contains(r, "HU 816 x"));  // filtr do BMW nie pasuje do Golfa
    // Rok poza zakresem produkcji (A = 2010, Golf VII od 2012) => brak dopasowania, propozycje
    r = c.call("GET", "/api/vin/WVWZZZAUZAW123456");
    CHECK(c.contains(r, "\"matchType\":\"none\""));
    CHECK(c.contains(r, "\"candidates\""));
    // Ręczny wybór pojazdu
    r = c.call("GET", "/api/vin/WVWZZZAUZAW123456?vehicleId=1");
    CHECK(c.contains(r, "\"matchType\":\"manual\""));
    // VIN bez kodu roku (Fiat) - dopasowanie tylko po wzorcu
    r = c.call("GET", "/api/vin/ZFA31200003123456");
    CHECK(c.contains(r, "\"model\":\"Panda\""));
    // Nieprawidłowy VIN
    CHECK_EQ(c.call("GET", "/api/vin/ABC").status, 400);

    // Żądanie bez nagłówka aplikacji (ochrona CSRF)
    http::Request bad;
    bad.method = "POST";
    bad.path = "/api/logout";
    CHECK_EQ(server.handle(bad).status, 403);

    // Administrator
    c.call("POST", "/api/logout");
    CHECK_EQ(c.call("GET", "/api/me").status, 401);
    CHECK_EQ(c.call("POST", "/api/login", "login=admin&password=admin123").status, 200);
    r = c.call("POST", "/api/products",
               "catalogNumber=TEST-1&name=Test%20czesc&categoryId=1&manufacturerId=1&price=12,50&quantity=3&minQuantity=1");
    CHECK_EQ(r.status, 201);
    CHECK(c.contains(r, "\"price\":12.5"));
    CHECK_EQ(c.call("POST", "/api/products", "catalogNumber=TEST-1&name=X&price=1&minQuantity=0").status, 409);
    CHECK_EQ(c.call("POST", "/api/products", "catalogNumber=TEST-2&name=X&price=-5&minQuantity=0").status, 400);
    CHECK_EQ(c.call("GET", "/api/users").status, 200);
    CHECK_EQ(c.call("POST", "/api/users", "login=nowy&fullName=Nowy&role=pracownik&password=krotkie").status, 400);
    CHECK_EQ(c.call("POST", "/api/users", "login=nowy&fullName=Nowy&role=pracownik&password=Haslo1234").status, 201);
    CHECK_EQ(c.call("DELETE", "/api/users/1").status, 400);  // nie można usunąć siebie

    // Próba SQL injection w parametrze wyszukiwania - traktowana jako zwykły tekst
    r = c.call("GET", "/api/products?q=%27%20OR%201%3D1%20--");
    CHECK_EQ(r.status, 200);
    CHECK(c.contains(r, "\"total\":0"));

    // Dane do wykresów i stan sesji
    r = c.call("GET", "/api/analytics?months=12");
    CHECK_EQ(r.status, 200);
    CHECK(c.contains(r, "\"byCategory\""));
    CHECK(c.contains(r, "\"monthly\""));
    CHECK(c.contains(r, "\"soldUnits\""));
    CHECK_EQ(c.call("GET", "/api/analytics?months=99").status, 400);
    r = c.call("GET", "/api/session");
    CHECK(c.contains(r, "\"mode\":\"server\""));
    CHECK(c.contains(r, "\"login\":\"admin\""));

    // Eksport danych dla wersji statycznej - bez skrótów haseł
    std::string exported = schema::exportJson(db).dump();
    CHECK(exported.find("\"movements\"") != std::string::npos);
    CHECK(exported.find("pbkdf2") == std::string::npos);

    // Blokada konta po 5 nieudanych próbach logowania
    c.call("POST", "/api/logout");
    for (int i = 0; i < 5; ++i) c.call("POST", "/api/login", "login=nowy&password=zle1234");
    CHECK_EQ(c.call("POST", "/api/login", "login=nowy&password=Haslo1234").status, 429);
}

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::cout << "=== Testy aplikacji MotoMagazyn ===\n";
    runTest("SHA-256 (wektory FIPS 180-4)", testSha256);
    runTest("HMAC-SHA256 i PBKDF2", testHmacAndPbkdf2);
    runTest("Hashowanie i weryfikacja haseł", testPasswords);
    runTest("Walidacja numeru VIN", testVinValidation);
    runTest("Cyfra kontrolna VIN", testVinCheckDigit);
    runTest("Rok modelowy i kraj produkcji", testVinYearAndRegion);
    runTest("Pełne dekodowanie VIN", testVinDecode);
    runTest("Funkcje pomocnicze HTTP", testHttpHelpers);
    runTest("Generowanie JSON", testJson);
    runTest("Pliki statyczne i żądania Range", testStaticFilesAndRange);
    runTest("Testy integracyjne API", testApiIntegration);
    std::cout << "\nWynik: " << g_passed << " sprawdzeń zaliczonych, " << g_failed << " niezaliczonych\n";
    return g_failed == 0 ? 0 : 1;
}
