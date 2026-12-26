// HttpServer.cpp - implementacja serwera HTTP
#include "HttpServer.h"
#include "Json.h"

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "ws2_32.lib")
  using socket_t = SOCKET;
  static const socket_t kInvalidSocket = INVALID_SOCKET;
  static void closeSocket(socket_t s) { closesocket(s); }
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <signal.h>
  #include <sys/socket.h>
  #include <sys/time.h>
  #include <unistd.h>
  using socket_t = int;
  static const socket_t kInvalidSocket = -1;
  static void closeSocket(socket_t s) { ::close(s); }
#endif

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;

namespace http {

// ---------------------------------------------------------------- Request / Response

static std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

static std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::string Request::header(const std::string& name) const {
    auto it = headers.find(toLower(name));
    return it == headers.end() ? "" : it->second;
}

std::string Request::cookie(const std::string& name) const {
    std::string all = header("cookie");
    std::stringstream ss(all);
    std::string part;
    while (std::getline(ss, part, ';')) {
        size_t eq = part.find('=');
        if (eq == std::string::npos) continue;
        if (trim(part.substr(0, eq)) == name) return trim(part.substr(eq + 1));
    }
    return "";
}

bool Request::has(const std::string& name) const {
    return form.count(name) > 0 || query.count(name) > 0;
}

std::string Request::get(const std::string& name, const std::string& def) const {
    auto it = form.find(name);
    if (it != form.end()) return it->second;
    it = query.find(name);
    if (it != query.end()) return it->second;
    return def;
}

void Response::setHeader(const std::string& name, const std::string& value) {
    for (auto& h : headers) {
        if (toLower(h.first) == toLower(name)) { h.second = value; return; }
    }
    headers.emplace_back(name, value);
}

void Response::addHeader(const std::string& name, const std::string& value) {
    headers.emplace_back(name, value);
}

void Response::json(const std::string& jsonBody) {
    body = jsonBody;
    setHeader("Content-Type", "application/json; charset=utf-8");
}

void Response::text(const std::string& textBody, int statusCode) {
    status = statusCode;
    body = textBody;
    setHeader("Content-Type", "text/plain; charset=utf-8");
}

// ---------------------------------------------------------------- funkcje pomocnicze

std::string urlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '+') {
            out += ' ';
        } else if (c == '%' && i + 2 < s.size() &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            out += c;
        }
    }
    return out;
}

std::map<std::string, std::string> parseQuery(const std::string& s) {
    std::map<std::string, std::string> result;
    std::stringstream ss(s);
    std::string pair;
    while (std::getline(ss, pair, '&')) {
        if (pair.empty()) continue;
        size_t eq = pair.find('=');
        if (eq == std::string::npos)
            result[urlDecode(pair)] = "";
        else
            result[urlDecode(pair.substr(0, eq))] = urlDecode(pair.substr(eq + 1));
    }
    return result;
}

std::vector<std::string> splitPath(const std::string& path) {
    std::vector<std::string> parts;
    std::stringstream ss(path);
    std::string seg;
    while (std::getline(ss, seg, '/'))
        if (!seg.empty()) parts.push_back(seg);
    return parts;
}

std::string statusText(int status) {
    switch (status) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 409: return "Conflict";
        case 206: return "Partial Content";
        case 413: return "Payload Too Large";
        case 416: return "Range Not Satisfiable";
        case 429: return "Too Many Requests";
        case 500: return "Internal Server Error";
        default: return "Unknown";
    }
}

std::string mimeType(const std::string& extension) {
    static const std::map<std::string, std::string> types = {
        {".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"},
        {".js", "application/javascript; charset=utf-8"}, {".json", "application/json"},
        {".png", "image/png"}, {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"},
        {".svg", "image/svg+xml"}, {".ico", "image/x-icon"}, {".txt", "text/plain; charset=utf-8"},
        {".webp", "image/webp"}, {".mp4", "video/mp4"}, {".webm", "video/webm"},
        {".vtt", "text/vtt; charset=utf-8"}, {".csv", "text/csv; charset=utf-8"}};
    auto it = types.find(toLower(extension));
    return it == types.end() ? "application/octet-stream" : it->second;
}

// ---------------------------------------------------------------- Server


Server::~Server() { stop(); }

void Server::route(const std::string& method, const std::string& pattern, Handler handler) {
    routes_.push_back({method, splitPath(pattern), std::move(handler)});
}

Response Server::handle(Request& req) const {
    Response res;
    try {
        if (req.path.rfind("/api/", 0) == 0) {
            std::vector<std::string> segs = splitPath(req.path);
            bool pathMatched = false;
            const Route* found = nullptr;
            std::map<std::string, std::string> params;

            for (const auto& r : routes_) {
                if (r.segments.size() != segs.size()) continue;
                std::map<std::string, std::string> p;
                bool ok = true;
                for (size_t i = 0; i < segs.size() && ok; ++i) {
                    if (!r.segments[i].empty() && r.segments[i][0] == ':')
                        p[r.segments[i].substr(1)] = segs[i];
                    else if (r.segments[i] != segs[i])
                        ok = false;
                }
                if (!ok) continue;
                pathMatched = true;
                if (r.method == req.method) { found = &r; params = std::move(p); break; }
            }

            if (!found)
                throw HttpError(pathMatched ? 405 : 404,
                                pathMatched ? "Metoda niedozwolona" : "Nie znaleziono zasobu");
            req.params = std::move(params);
            found->handler(req, res);
        } else {
            if (req.method != "GET" && req.method != "HEAD") throw HttpError(405, "Metoda niedozwolona");
            serveStatic(req, res);
        }
    } catch (const HttpError& e) {
        res = Response();
        res.status = e.status();
        res.json("{\"error\":\"" + Json::escape(e.what()) + "\"}");
    } catch (const std::exception& e) {
        res = Response();
        res.status = 500;
        res.json("{\"error\":\"Wewnętrzny błąd serwera\"}");
        std::lock_guard<std::mutex> lk(logMutex_);
        std::cerr << "[BLAD] " << req.method << " " << req.path << ": " << e.what() << "\n";
    }

    // Nagłówki bezpieczeństwa dodawane do każdej odpowiedzi
    res.setHeader("X-Content-Type-Options", "nosniff");
    res.setHeader("X-Frame-Options", "DENY");
    res.setHeader("Referrer-Policy", "same-origin");
    res.setHeader("Content-Security-Policy",
                  "default-src 'self'; style-src 'self'; script-src 'self'; img-src 'self' data:");
    if (req.path.rfind("/api/", 0) == 0) res.setHeader("Cache-Control", "no-store");
    return res;
}

void Server::serveStatic(const Request& req, Response& res) const {
    std::string rel = req.path == "/" ? "/index.html" : req.path;
    // Ochrona przed path traversal (np. /../../plik)
    if (rel.find("..") != std::string::npos || rel.find('\\') != std::string::npos ||
        rel.find('\0') != std::string::npos || rel.find(':') != std::string::npos)
        throw HttpError(400, "Nieprawidłowa ścieżka");

    fs::path file = fs::path(staticDir_) / fs::u8path(rel.substr(1));
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) throw HttpError(404, "Nie znaleziono pliku");

    std::ifstream in(file, std::ios::binary);
    if (!in) throw HttpError(404, "Nie znaleziono pliku");
    std::ostringstream ss;
    ss << in.rdbuf();
    res.body = ss.str();
    res.setHeader("Content-Type", mimeType(file.extension().string()));
    res.setHeader("Cache-Control", "no-cache");
    res.setHeader("Accept-Ranges", "bytes");

    // Obsługa żądań częściowych (Range) - wymagana do przewijania filmów w przeglądarce
    std::string range = req.header("range");
    if (range.rfind("bytes=", 0) == 0 && !res.body.empty()) {
        size_t size = res.body.size();
        size_t dash = range.find('-');
        try {
            std::string a = range.substr(6, dash - 6), b = range.substr(dash + 1);
            size_t start, end;
            if (a.empty()) {  // bytes=-N (ostatnie N bajtów)
                size_t n = std::stoull(b);
                start = n >= size ? 0 : size - n;
                end = size - 1;
            } else {
                start = std::stoull(a);
                end = b.empty() ? size - 1 : std::min<size_t>(std::stoull(b), size - 1);
            }
            if (start > end || start >= size) throw HttpError(416, "Nieprawidłowy zakres");
            res.body = res.body.substr(start, end - start + 1);
            res.status = 206;
            res.setHeader("Content-Range", "bytes " + std::to_string(start) + "-" + std::to_string(end) + "/" +
                                               std::to_string(size));
        } catch (const std::logic_error&) {
            // nieczytelny nagłówek Range - zwracamy cały plik
        }
    }
}

void Server::log(const Request& req, const Response& res) const {
    if (!logging_) return;
    std::lock_guard<std::mutex> lk(logMutex_);
    std::cout << req.remoteAddr << "  " << req.method << " " << req.path << "  -> " << res.status
              << std::endl;
}

// Odczyt danych z gniazda - zwraca liczbę bajtów lub <= 0 przy błędzie/końcu
static int recvSome(socket_t s, char* buf, int len) {
    return static_cast<int>(::recv(s, buf, len, 0));
}

static bool sendAll(socket_t s, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
#ifdef _WIN32
        int n = ::send(s, data.data() + sent, static_cast<int>(data.size() - sent), 0);
#else
        int n = static_cast<int>(::send(s, data.data() + sent, data.size() - sent, MSG_NOSIGNAL));
#endif
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

void Server::handleConnection(std::uintptr_t rawSock, const std::string& remoteAddr) {
    socket_t sock = static_cast<socket_t>(rawSock);

    // Limit czasu na odbiór danych (10 s) - ochrona przed "wiszącymi" połączeniami
#ifdef _WIN32
    DWORD timeout = 10000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
    timeval tv{10, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

    Request req;
    req.remoteAddr = remoteAddr;
    Response res;
    std::string data;
    char buf[8192];
    size_t headerEnd = std::string::npos;

    // 1. Odczyt nagłówków
    while ((headerEnd = data.find("\r\n\r\n")) == std::string::npos) {
        if (data.size() > kMaxHeaderSize) { closeSocket(sock); return; }
        int n = recvSome(sock, buf, sizeof(buf));
        if (n <= 0) { closeSocket(sock); return; }
        data.append(buf, static_cast<size_t>(n));
    }

    bool parsed = true;
    std::istringstream hs(data.substr(0, headerEnd));
    std::string line;
    std::getline(hs, line);
    {
        std::istringstream rl(trim(line));
        std::string target, version;
        rl >> req.method >> target >> version;
        if (req.method.empty() || target.empty() || target[0] != '/') parsed = false;
        size_t q = target.find('?');
        req.path = urlDecode(target.substr(0, q));
        if (q != std::string::npos) {
            req.rawQuery = target.substr(q + 1);
            req.query = parseQuery(req.rawQuery);
        }
    }
    while (std::getline(hs, line)) {
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        req.headers[toLower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
    }

    // 2. Odczyt treści żądania
    size_t contentLength = 0;
    if (!req.header("content-length").empty()) {
        try { contentLength = static_cast<size_t>(std::stoull(req.header("content-length"))); }
        catch (...) { parsed = false; }
    }

    if (!parsed) {
        res.status = 400;
        res.json("{\"error\":\"Nieprawidłowe żądanie\"}");
    } else if (contentLength > kMaxBodySize) {
        res.status = 413;
        res.json("{\"error\":\"Zbyt duże żądanie\"}");
    } else {
        req.body = data.substr(headerEnd + 4);
        while (req.body.size() < contentLength) {
            int n = recvSome(sock, buf, sizeof(buf));
            if (n <= 0) { closeSocket(sock); return; }
            req.body.append(buf, static_cast<size_t>(n));
        }
        req.body.resize(contentLength);
        if (req.header("content-type").rfind("application/x-www-form-urlencoded", 0) == 0)
            req.form = parseQuery(req.body);
        res = handle(req);
    }

    // 3. Wysłanie odpowiedzi
    std::ostringstream out;
    out << "HTTP/1.1 " << res.status << " " << statusText(res.status) << "\r\n";
    for (const auto& h : res.headers) out << h.first << ": " << h.second << "\r\n";
    out << "Content-Length: " << res.body.size() << "\r\n";
    out << "Connection: close\r\n\r\n";
    std::string payload = out.str();
    if (req.method != "HEAD") payload += res.body;
    sendAll(sock, payload);
    log(req, res);
    closeSocket(sock);
}

bool Server::listen(const std::string& host, int port) {
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "Nie udało się zainicjalizować Winsock\n";
        return false;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    socket_t ls = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == kInvalidSocket) return false;

#ifndef _WIN32
    int yes = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        std::cerr << "Nieprawidłowy adres: " << host << "\n";
        closeSocket(ls);
        return false;
    }
    if (::bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        ::listen(ls, SOMAXCONN) != 0) {
        std::cerr << "Nie można otworzyć portu " << port
                  << " (może jest zajęty przez inny program?)\n";
        closeSocket(ls);
        return false;
    }

    listenSocket_ = static_cast<std::uintptr_t>(ls);
    running_ = true;

    // Główna pętla: czekamy na połączenie (accept) i każde obsługujemy w osobnym wątku,
    // dzięki temu kilku użytkowników może korzystać z aplikacji jednocześnie.

    while (running_) {
        sockaddr_in client{};
#ifdef _WIN32
        int len = sizeof(client);
#else
        socklen_t len = sizeof(client);
#endif
        socket_t cs = ::accept(ls, reinterpret_cast<sockaddr*>(&client), &len);
        if (cs == kInvalidSocket) {
            if (!running_) break;
            continue;
        }
        char ip[INET_ADDRSTRLEN] = {0};
        inet_ntop(AF_INET, &client.sin_addr, ip, sizeof(ip));
        std::thread(&Server::handleConnection, this, static_cast<std::uintptr_t>(cs), std::string(ip)).detach();
    }
    return true;
}

void Server::stop() {
    if (!running_.exchange(false)) return;
    closeSocket(static_cast<socket_t>(listenSocket_));
#ifdef _WIN32
    WSACleanup();
#endif
}

}  // namespace http
