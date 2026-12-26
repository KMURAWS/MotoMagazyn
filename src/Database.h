// Database.h - obiektowa nakładka na bibliotekę SQLite (RAII, zapytania parametryzowane)
#pragma once

#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "Json.h"

struct sqlite3;
struct sqlite3_stmt;

class DbError : public std::runtime_error {
public:
    DbError(const std::string& msg, int code) : std::runtime_error(msg), code_(code) {}
    int code() const { return code_; }
    bool isConstraint() const { return (code_ & 0xFF) == 19; }  // SQLITE_CONSTRAINT
private:
    int code_;
};

// Wartość parametru zapytania budowanego dynamicznie (np. filtry wyszukiwania)
using DbValue = std::variant<std::nullptr_t, long long, double, std::string>;

class Statement {
public:
    Statement(sqlite3* db, const std::string& sql);
    ~Statement();
    Statement(Statement&& other) noexcept;
    Statement& operator=(Statement&& other) noexcept;
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int index, std::nullptr_t);
    void bind(int index, int value);
    void bind(int index, long long value);
    void bind(int index, double value);
    void bind(int index, const std::string& value);
    void bind(int index, const char* value);
    void bind(int index, const DbValue& value);
    template <class T>
    void bind(int index, const std::optional<T>& value) {
        if (value) bind(index, *value); else bind(index, nullptr);
    }

    bool step();  // true = dostępny kolejny wiersz
    void run();   // wykonanie bez zwracania wierszy

    int columnCount() const;
    bool isNull(int col) const;
    long long getInt(int col) const;
    double getDouble(int col) const;
    std::string getText(int col) const;

    Json rowToJson() const;  // bieżący wiersz -> obiekt JSON (nazwy kolumn jako klucze)

private:
    sqlite3* db_ = nullptr;
    sqlite3_stmt* stmt_ = nullptr;
};

class Database {
public:
    explicit Database(const std::string& path);
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    void exec(const std::string& sql);  // wiele instrukcji, bez parametrów

    // Zapytanie parametryzowane: znaki ? w SQL są zastępowane kolejnymi argumentami.
    //   db.query("SELECT * FROM products WHERE id = ? AND price < ?", 5, 100.0)
    // "Args..." oznacza dowolną liczbę argumentów dowolnego typu. Linia (st.bind(i++, args), ...)
    // to pętla po argumentach: bind(1, 5), potem bind(2, 100.0). Wartości nigdy nie są
    // wklejane do tekstu SQL, więc atak SQL injection jest niemożliwy.
    template <class... Args>
    Statement query(const std::string& sql, const Args&... args) {
        Statement st(db_, sql);
        int i = 1;
        (st.bind(i++, args), ...);
        return st;
    }

    // Wersja z listą parametrów budowaną w trakcie działania programu (np. filtry wyszukiwania,
    // gdzie liczba warunków zależy od tego, co wybrał użytkownik)
    Statement queryV(const std::string& sql, const std::vector<DbValue>& args);

    // Wykonanie polecenia (INSERT/UPDATE/DELETE)
    template <class... Args>
    void run(const std::string& sql, const Args&... args) { query(sql, args...).run(); }

    // Wszystkie wiersze jako tablica JSON
    template <class... Args>
    Json queryJson(const std::string& sql, const Args&... args) {
        Statement st = query(sql, args...);
        return collect(st);
    }
    Json queryJsonV(const std::string& sql, const std::vector<DbValue>& args);

    // Jeden wiersz jako obiekt JSON (albo null, gdy brak wyników)
    template <class... Args>
    Json queryOneJson(const std::string& sql, const Args&... args) {
        Statement st = query(sql, args...);
        return st.step() ? st.rowToJson() : Json();
    }

    // Pojedyncza wartość liczbowa (np. COUNT(*))
    template <class... Args>
    long long scalar(const std::string& sql, const Args&... args) {
        Statement st = query(sql, args...);
        return st.step() && !st.isNull(0) ? st.getInt(0) : 0;
    }

    long long lastInsertId() const;
    int changes() const;

    // Blokada chroniąca połączenie przy pracy wielowątkowej serwera
    std::unique_lock<std::recursive_mutex> lock() {
        return std::unique_lock<std::recursive_mutex>(mutex_);
    }

private:
    static Json collect(Statement& st);
    sqlite3* db_ = nullptr;
    std::recursive_mutex mutex_;
};

// Transakcja RAII - wycofywana automatycznie, jeżeli nie wywołano commit()
class Transaction {
public:
    explicit Transaction(Database& db) : db_(db) { db_.exec("BEGIN"); }
    ~Transaction() {
        if (!done_) {
            try { db_.exec("ROLLBACK"); } catch (...) {}
        }
    }
    void commit() { db_.exec("COMMIT"); done_ = true; }
private:
    Database& db_;
    bool done_ = false;
};
