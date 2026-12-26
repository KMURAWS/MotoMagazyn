// Api.cpp - rejestracja tras, kontrola dostępu, moduł logowania i użytkowników
#include "Api.h"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <ctime>

#include "Security.h"

using http::HttpError;
using http::Request;
using http::Response;

long long nowUnix() { return static_cast<long long>(std::time(nullptr)); }

// ---------------------------------------------------------------- walidacja parametrów

namespace param {

static std::string trimmed(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::string str(const Request& req, const std::string& name, size_t maxLen, bool required) {
    std::string v = trimmed(req.get(name));
    if (required && v.empty()) throw HttpError(400, "Pole '" + name + "' jest wymagane");
    if (v.size() > maxLen) throw HttpError(400, "Pole '" + name + "' jest zbyt długie");
    return v;
}

long long integer(const Request& req, const std::string& name, long long minValue, long long maxValue) {
    std::string v = trimmed(req.get(name));
    if (v.empty()) throw HttpError(400, "Pole '" + name + "' jest wymagane");
    char* end = nullptr;
    errno = 0;
    long long n = std::strtoll(v.c_str(), &end, 10);
    if (errno != 0 || *end != '\0' || n < minValue || n > maxValue)
        throw HttpError(400, "Nieprawidłowa wartość pola '" + name + "'");
    return n;
}

std::optional<long long> optInteger(const Request& req, const std::string& name) {
    if (trimmed(req.get(name)).empty()) return std::nullopt;
    return integer(req, name, 0, 9000000000000000000LL);
}

double number(const Request& req, const std::string& name, double minValue, double maxValue) {
    std::string v = trimmed(req.get(name));
    if (v.empty()) throw HttpError(400, "Pole '" + name + "' jest wymagane");
    for (char& c : v)
        if (c == ',') c = '.';  // dopuszczamy polski zapis z przecinkiem
    char* end = nullptr;
    double d = std::strtod(v.c_str(), &end);
    if (*end != '\0' || d < minValue || d > maxValue)
        throw HttpError(400, "Nieprawidłowa wartość pola '" + name + "'");
    return d;
}

std::optional<double> optNumber(const Request& req, const std::string& name) {
    if (trimmed(req.get(name)).empty()) return std::nullopt;
    return number(req, name, 0, 1e12);
}

long long pathId(const Request& req, const std::string& name) {
    auto it = req.params.find(name);
    if (it == req.params.end()) throw HttpError(400, "Brak identyfikatora");
    char* end = nullptr;
    long long n = std::strtoll(it->second.c_str(), &end, 10);
    if (*end != '\0' || n <= 0) throw HttpError(400, "Nieprawidłowy identyfikator");
    return n;
}

bool flag(const Request& req, const std::string& name) {
    std::string v = req.get(name);
    return v == "1" || v == "true" || v == "on";
}

}  // namespace param

// ---------------------------------------------------------------- infrastruktura

void Api::add(const std::string& method, const std::string& path, Access access, Handler handler) {
    server_.route(method, path, [this, method, access, handler](const Request& req, Response& res) {
        // Ochrona przed CSRF: operacje zmieniające dane muszą mieć nagłówek ustawiany przez
        // aplikację (przeglądarka nie pozwala innym stronom dodać go bez zgody serwera - CORS).
        if (method != "GET" && req.header("x-requested-with") != "MotoMagazyn")
            throw HttpError(403, "Żądanie odrzucone (brak nagłówka aplikacji)");

        auto lock = db_.lock();  // jedno połączenie z bazą współdzielone przez wątki
        std::optional<User> user;
        if (access != Access::Public) {
            user = currentUser(req);
            if (!user) throw HttpError(401, "Sesja wygasła lub nie jesteś zalogowany");
            if (access == Access::Admin && !user->isAdmin())
                throw HttpError(403, "Brak uprawnień - funkcja dostępna tylko dla administratora");
        }
        try {
            Json result = handler(req, res, user ? &*user : nullptr);
            res.json(result.dump());
        } catch (const DbError& e) {
            if (e.isConstraint())
                throw HttpError(409, "Operacja narusza spójność danych (duplikat lub powiązane rekordy)");
            throw;
        }
    });
}

std::optional<User> Api::currentUser(const Request& req) {
    std::string token = req.cookie("session");
    if (token.size() != 64) return std::nullopt;
    std::string tokenHash = security::hashToken(token);

    Statement st = db_.query(
        "SELECT u.id, u.login, u.full_name, u.role, s.expires_at FROM sessions s "
        "JOIN users u ON u.id = s.user_id WHERE s.token_hash = ? AND s.expires_at > ? AND u.active = 1",
        tokenHash, nowUnix());
    if (!st.step()) return std::nullopt;

    User u;
    u.id = st.getInt(0);
    u.login = st.getText(1);
    u.fullName = st.getText(2);
    u.role = st.getText(3);

    // Przedłużenie sesji przy aktywności (gdy minęła ponad połowa czasu życia)
    if (st.getInt(4) - nowUnix() < kSessionLifetime / 2)
        db_.run("UPDATE sessions SET expires_at = ? WHERE token_hash = ?", nowUnix() + kSessionLifetime,
                tokenHash);
    return u;
}

static Json userJson(const User& u) {
    Json j = Json::object();
    j["id"] = u.id;
    j["login"] = u.login;
    j["fullName"] = u.fullName;
    j["role"] = u.role;
    return j;
}

void Api::registerRoutes() {
    registerAuthRoutes();
    registerUserRoutes();
    registerProductRoutes();
    registerStockRoutes();
    registerVinRoutes();
    registerDictionaryRoutes();
}

// ---------------------------------------------------------------- logowanie

void Api::registerAuthRoutes() {
    add("POST", "/api/login", Access::Public, [this](const Request& req, Response& res, const User*) {
        std::string login = param::str(req, "login", 64, true);
        std::string password = param::str(req, "password", 128, true);
        const char* genericError = "Nieprawidłowy login lub hasło";

        Statement st = db_.query(
            "SELECT id, full_name, role, password_hash, active, failed_attempts, locked_until "
            "FROM users WHERE login = ?", login);
        if (!st.step()) {
            // Weryfikacja "na pusto" - czas odpowiedzi nie zdradza, czy login istnieje
            static const std::string dummy = security::hashPassword("haslo-pozorne-123");
            security::verifyPassword(password, dummy);
            throw HttpError(401, genericError);
        }
        User u;
        u.id = st.getInt(0);
        u.login = login;
        u.fullName = st.getText(1);
        u.role = st.getText(2);
        std::string hash = st.getText(3);
        bool active = st.getInt(4) != 0;
        long long failed = st.getInt(5);
        long long lockedUntil = st.getInt(6);

        if (lockedUntil > nowUnix()) {
            long long minutes = (lockedUntil - nowUnix() + 59) / 60;
            throw HttpError(429, "Konto zablokowane po zbyt wielu nieudanych próbach. Spróbuj za " +
                                     std::to_string(minutes) + " min.");
        }
        if (!security::verifyPassword(password, hash)) {
            if (failed + 1 >= kMaxFailedLogins)
                db_.run("UPDATE users SET failed_attempts = 0, locked_until = ? WHERE id = ?",
                        nowUnix() + kLockSeconds, u.id);
            else
                db_.run("UPDATE users SET failed_attempts = failed_attempts + 1 WHERE id = ?", u.id);
            throw HttpError(401, genericError);
        }
        if (!active) throw HttpError(403, "Konto jest nieaktywne - skontaktuj się z administratorem");

        db_.run("UPDATE users SET failed_attempts = 0, locked_until = 0 WHERE id = ?", u.id);
        db_.run("DELETE FROM sessions WHERE expires_at <= ?", nowUnix());

        std::string token = security::generateToken();
        db_.run("INSERT INTO sessions(token_hash, user_id, expires_at) VALUES (?, ?, ?)",
                security::hashToken(token), u.id, nowUnix() + kSessionLifetime);
        res.addHeader("Set-Cookie", "session=" + token + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" +
                                        std::to_string(kSessionLifetime));
        return userJson(u);
    });

    add("POST", "/api/logout", Access::Public, [this](const Request& req, Response& res, const User*) {
        std::string token = req.cookie("session");
        if (!token.empty())
            db_.run("DELETE FROM sessions WHERE token_hash = ?", security::hashToken(token));
        res.addHeader("Set-Cookie", "session=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
        Json j = Json::object();
        j["ok"] = true;
        return j;
    });

    // Stan sesji bez błędu 401 - używane przy starcie aplikacji (brak błędów w konsoli przeglądarki)
    add("GET", "/api/session", Access::Public, [this](const Request& req, Response&, const User*) {
        Json j = Json::object();
        auto user = currentUser(req);
        j["mode"] = "server";
        j["user"] = user ? userJson(*user) : Json();
        return j;
    });

    add("GET", "/api/me", Access::Employee,
        [](const Request&, Response&, const User* user) { return userJson(*user); });

    add("POST", "/api/me/password", Access::Employee,
        [this](const Request& req, Response&, const User* user) {
            std::string current = param::str(req, "currentPassword", 128, true);
            std::string next = param::str(req, "newPassword", 128, true);
            Statement st = db_.query("SELECT password_hash FROM users WHERE id = ?", user->id);
            if (!st.step() || !security::verifyPassword(current, st.getText(0)))
                throw HttpError(400, "Obecne hasło jest nieprawidłowe");
            std::string problem = security::checkPasswordStrength(next);
            if (!problem.empty()) throw HttpError(400, problem);

            db_.run("UPDATE users SET password_hash = ? WHERE id = ?", security::hashPassword(next), user->id);
            // Wylogowanie pozostałych sesji użytkownika
            db_.run("DELETE FROM sessions WHERE user_id = ? AND token_hash <> ?", user->id,
                    security::hashToken(req.cookie("session")));
            Json j = Json::object();
            j["ok"] = true;
            return j;
        });
}

// ---------------------------------------------------------------- zarządzanie użytkownikami

static bool validLogin(const std::string& login) {
    if (login.size() < 3 || login.size() > 32) return false;
    for (unsigned char c : login)
        if (!(std::isalnum(c) || c == '.' || c == '_' || c == '-')) return false;
    return true;
}

static std::string validRole(const std::string& role) {
    if (role != "admin" && role != "pracownik")
        throw HttpError(400, "Nieprawidłowa rola (dozwolone: admin, pracownik)");
    return role;
}

void Api::registerUserRoutes() {
    add("GET", "/api/users", Access::Admin, [this](const Request&, Response&, const User*) {
        return db_.queryJson(
            "SELECT id, login, full_name AS fullName, role, active, created_at AS createdAt, "
            "CASE WHEN locked_until > ? THEN 1 ELSE 0 END AS locked FROM users ORDER BY login",
            nowUnix());
    });

    add("POST", "/api/users", Access::Admin, [this](const Request& req, Response& res, const User*) {
        std::string login = param::str(req, "login", 32, true);
        std::string fullName = param::str(req, "fullName", 100, true);
        std::string role = validRole(param::str(req, "role", 20, true));
        std::string password = param::str(req, "password", 128, true);
        if (!validLogin(login))
            throw HttpError(400, "Login: 3-32 znaki, dozwolone litery, cyfry oraz . _ -");
        if (db_.scalar("SELECT COUNT(*) FROM users WHERE login = ?", login) > 0)
            throw HttpError(409, "Użytkownik o takim loginie już istnieje");
        std::string problem = security::checkPasswordStrength(password);
        if (!problem.empty()) throw HttpError(400, problem);

        db_.run("INSERT INTO users(login, full_name, password_hash, role) VALUES (?, ?, ?, ?)", login,
                fullName, security::hashPassword(password), role);
        res.status = 201;
        Json j = Json::object();
        j["id"] = db_.lastInsertId();
        return j;
    });

    add("PUT", "/api/users/:id", Access::Admin, [this](const Request& req, Response&, const User* me) {
        long long id = param::pathId(req);
        if (db_.scalar("SELECT COUNT(*) FROM users WHERE id = ?", id) == 0)
            throw HttpError(404, "Nie znaleziono użytkownika");
        std::string fullName = param::str(req, "fullName", 100, true);
        std::string role = validRole(param::str(req, "role", 20, true));
        bool active = param::flag(req, "active");
        std::string password = param::str(req, "password", 128, false);

        if (id == me->id && (role != "admin" || !active))
            throw HttpError(400, "Nie możesz odebrać sobie uprawnień administratora ani dezaktywować własnego konta");

        db_.run("UPDATE users SET full_name = ?, role = ?, active = ?, locked_until = 0, "
                "failed_attempts = 0 WHERE id = ?", fullName, role, active ? 1 : 0, id);
        if (!password.empty()) {
            std::string problem = security::checkPasswordStrength(password);
            if (!problem.empty()) throw HttpError(400, problem);
            db_.run("UPDATE users SET password_hash = ? WHERE id = ?", security::hashPassword(password), id);
            db_.run("DELETE FROM sessions WHERE user_id = ?", id);
        }
        if (!active) db_.run("DELETE FROM sessions WHERE user_id = ?", id);
        Json j = Json::object();
        j["ok"] = true;
        return j;
    });

    add("DELETE", "/api/users/:id", Access::Admin, [this](const Request& req, Response&, const User* me) {
        long long id = param::pathId(req);
        if (id == me->id) throw HttpError(400, "Nie możesz usunąć własnego konta");
        db_.run("DELETE FROM users WHERE id = ?", id);
        if (db_.changes() == 0) throw HttpError(404, "Nie znaleziono użytkownika");
        Json j = Json::object();
        j["ok"] = true;
        return j;
    });
}
