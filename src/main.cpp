// main.cpp - punkt startowy aplikacji MotoMagazyn
//
// Aplikacja internetowa do zarządzania asortymentem sklepu motoryzacyjnego
// z modułem wyszukiwania części po numerze VIN.
//
// Uruchomienie:  MotoMagazyn.exe [port] [adres]
//   port   - domyślnie 8080
//   adres  - domyślnie 127.0.0.1 (tylko ten komputer); 0.0.0.0 = dostęp z sieci lokalnej
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

#include "Api.h"
#include "Database.h"
#include "HttpServer.h"
#include "Schema.h"

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <shellapi.h>
#endif

namespace fs = std::filesystem;

// Szuka katalogu "web" z plikami interfejsu (obok programu lub w katalogach nadrzędnych)
static fs::path findWebDir(const fs::path& exeDir) {
    const fs::path candidates[] = {
        exeDir / "web", fs::current_path() / "web", exeDir / ".." / "web",
        exeDir / ".." / ".." / "web", exeDir / ".." / ".." / ".." / "web"};
    for (const auto& c : candidates) {
        std::error_code ec;
        if (fs::exists(c / "index.html", ec)) return fs::canonical(c);
    }
    return {};
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);  // polskie znaki w konsoli
#endif

    // Tryb eksportu: MotoMagazyn.exe --export-json web/data/sklep.json
    if (argc > 2 && std::string(argv[1]) == "--export-json") {
        try {
            Database db(":memory:");
            schema::create(db);
            schema::seedDemoData(db);
            std::ofstream out(fs::u8path(argv[2]), std::ios::binary);
            out << schema::exportJson(db).dump();
            std::cout << "Zapisano dane demonstracyjne do pliku " << argv[2] << std::endl;
            return out ? 0 : 1;
        } catch (const std::exception& e) {
            std::cerr << "Błąd eksportu: " << e.what() << "\n";
            return 1;
        }
    }

    int port = 8080;
    std::string host = "127.0.0.1";
    if (argc > 1) {
        try { port = std::stoi(argv[1]); } catch (...) {
            std::cerr << "Nieprawidłowy numer portu: " << argv[1] << "\n";
            return 1;
        }
    }
    if (argc > 2) host = argv[2];

    std::error_code ec;
    fs::path exeDir = fs::absolute(fs::path(argv[0]), ec).parent_path();
    fs::path webDir = findWebDir(exeDir);
    if (webDir.empty()) {
        std::cerr << "Nie znaleziono katalogu 'web' z plikami strony (index.html).\n"
                     "Upewnij się, że katalog web znajduje się obok pliku programu.\n";
        return 1;
    }

    try {
        fs::path dbPath = exeDir / "sklep.db";
        Database db(dbPath.u8string());  // SQLite oczekuje ścieżki w UTF-8
        schema::create(db);
        bool seeded = schema::seedDemoData(db);

        http::Server server;
        server.setStaticDir(webDir.string());
        Api api(db, server);
        api.registerRoutes();

        std::string url = "http://" + std::string(host == "0.0.0.0" ? "localhost" : host) + ":" +
                          std::to_string(port);
        std::cout << "==============================================================\n"
                  << "  MotoMagazyn - system zarządzania asortymentem sklepu moto\n"
                  << "==============================================================\n"
                  << "  Baza danych : " << dbPath.u8string() << "\n"
                  << "  Pliki strony: " << webDir.u8string() << "\n";
        if (seeded)
            std::cout << "  Utworzono nową bazę z danymi przykładowymi.\n"
                      << "  Konta: admin / admin123   oraz   pracownik / pracownik123\n";
        std::cout << "\n  Otwórz w przeglądarce:  " << url << "\n"
                  << "  Zatrzymanie serwera: zamknij okno lub naciśnij Ctrl+C\n"
                  << "==============================================================\n" << std::endl;

#ifdef _WIN32
        // Automatyczne otwarcie przeglądarki chwilę po uruchomieniu serwera
        std::thread([url] {
            std::this_thread::sleep_for(std::chrono::milliseconds(700));
            ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }).detach();
#endif
        if (!server.listen(host, port)) return 1;
    } catch (const std::exception& e) {
        std::cerr << "Błąd krytyczny: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
