// HttpServer.h - prosty serwer HTTP/1.1 oparty na gniazdach (Winsock / POSIX).
// Działanie w skrócie:
//   1. listen() otwiera port i w pętli przyjmuje połączenia (accept),
//   2. każde połączenie obsługuje osobny wątek: odczyt żądania -> handle() -> wysłanie odpowiedzi,
//   3. handle() kieruje adresy /api/... do zarejestrowanych funkcji (route), a pozostałe
//      adresy traktuje jako pliki strony z katalogu web (index.html, css, js, ...).
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace http {

struct Request {
    std::string method;
    std::string path;      // ścieżka bez query string (zdekodowana)
    std::string rawQuery;
    std::string body;
    std::string remoteAddr;
    std::map<std::string, std::string> headers;  // nazwy nagłówków małymi literami
    std::map<std::string, std::string> query;    // parametry z adresu URL
    std::map<std::string, std::string> form;     // parametry z treści (x-www-form-urlencoded)
    std::map<std::string, std::string> params;   // parametry ścieżki, np. :id

    std::string header(const std::string& name) const;
    std::string cookie(const std::string& name) const;
    bool has(const std::string& name) const;  // form lub query
    std::string get(const std::string& name, const std::string& def = "") const;
};

struct Response {
    int status = 200;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;

    void setHeader(const std::string& name, const std::string& value);
    void addHeader(const std::string& name, const std::string& value);
    void json(const std::string& jsonBody);
    void text(const std::string& textBody, int statusCode = 200);
};

// Wyjątek zgłaszany przez obsługę żądania - zamieniany na odpowiedź z kodem błędu
class HttpError : public std::runtime_error {
public:
    HttpError(int status, const std::string& message)
        : std::runtime_error(message), status_(status) {}
    int status() const { return status_; }
private:
    int status_;
};

using Handler = std::function<void(const Request&, Response&)>;

class Server {
public:
    Server() = default;
    ~Server();

    void route(const std::string& method, const std::string& pattern, Handler handler);
    void setStaticDir(const std::string& dir) { staticDir_ = dir; }
    void setLogging(bool enabled) { logging_ = enabled; }

    // Uruchamia serwer (blokująco). Zwraca false, gdy nie udało się otworzyć portu.
    bool listen(const std::string& host, int port);
    void stop();

    // Obsługa pojedynczego żądania bez warstwy sieciowej (używane także w testach)
    Response handle(Request& req) const;

    static constexpr size_t kMaxHeaderSize = 16 * 1024;
    static constexpr size_t kMaxBodySize = 1024 * 1024;

private:
    struct Route {
        std::string method;
        std::vector<std::string> segments;
        Handler handler;
    };

    void handleConnection(std::uintptr_t sock, const std::string& remoteAddr);
    void serveStatic(const Request& req, Response& res) const;
    void log(const Request& req, const Response& res) const;

    std::vector<Route> routes_;
    std::string staticDir_;
    bool logging_ = true;

    std::atomic<bool> running_{false};
    std::uintptr_t listenSocket_ = 0;
    mutable std::mutex logMutex_;  // wątki piszą do konsoli po kolei
};

// Funkcje pomocnicze (publiczne, aby można je było testować)
std::string urlDecode(const std::string& s);
std::map<std::string, std::string> parseQuery(const std::string& s);
std::string statusText(int status);
std::string mimeType(const std::string& extension);
std::vector<std::string> splitPath(const std::string& path);

}  // namespace http
