// Api.h - REST API aplikacji (moduły: użytkownicy, asortyment, magazyn, VIN, słowniki)
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "Database.h"
#include "HttpServer.h"
#include "Json.h"

struct User {
    long long id = 0;
    std::string login;
    std::string fullName;
    std::string role;
    bool isAdmin() const { return role == "admin"; }
};

class Api {
public:
    Api(Database& db, http::Server& server) : db_(db), server_(server) {}
    void registerRoutes();

    static constexpr long long kSessionLifetime = 8 * 60 * 60;  // 8 godzin
    static constexpr int kMaxFailedLogins = 5;
    static constexpr long long kLockSeconds = 5 * 60;           // blokada konta na 5 minut

private:
    enum class Access { Public, Employee, Admin };
    using Handler = std::function<Json(const http::Request&, http::Response&, const User*)>;

    void add(const std::string& method, const std::string& path, Access access, Handler handler);
    std::optional<User> currentUser(const http::Request& req);

    void registerAuthRoutes();
    void registerProductRoutes();
    void registerStockRoutes();
    void registerVinRoutes();
    void registerDictionaryRoutes();
    void registerUserRoutes();

    Json productDetails(long long id);
    Json substitutesOf(long long productId);

    Database& db_;
    http::Server& server_;
};

// ---------------------------------------------------------------- walidacja parametrów

namespace param {

std::string str(const http::Request& req, const std::string& name, size_t maxLen, bool required);
long long integer(const http::Request& req, const std::string& name, long long minValue,
                  long long maxValue);
std::optional<long long> optInteger(const http::Request& req, const std::string& name);
double number(const http::Request& req, const std::string& name, double minValue, double maxValue);
std::optional<double> optNumber(const http::Request& req, const std::string& name);
long long pathId(const http::Request& req, const std::string& name = "id");
bool flag(const http::Request& req, const std::string& name);

}  // namespace param

long long nowUnix();
