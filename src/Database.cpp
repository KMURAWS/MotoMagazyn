// Database.cpp - implementacja nakładki na SQLite
#include "Database.h"

#include <sqlite3.h>

// ---------------------------------------------------------------- Statement

Statement::Statement(sqlite3* db, const std::string& sql) : db_(db) {
    int rc = sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt_, nullptr);
    if (rc != SQLITE_OK)
        throw DbError(std::string("Błąd SQL: ") + sqlite3_errmsg(db_) + " [" + sql + "]", rc);
}

Statement::~Statement() {
    if (stmt_) sqlite3_finalize(stmt_);
}

Statement::Statement(Statement&& other) noexcept : db_(other.db_), stmt_(other.stmt_) {
    other.stmt_ = nullptr;
}

Statement& Statement::operator=(Statement&& other) noexcept {
    if (this != &other) {
        if (stmt_) sqlite3_finalize(stmt_);
        db_ = other.db_;
        stmt_ = other.stmt_;
        other.stmt_ = nullptr;
    }
    return *this;
}

void Statement::bind(int index, std::nullptr_t) { sqlite3_bind_null(stmt_, index); }
void Statement::bind(int index, int value) { sqlite3_bind_int(stmt_, index, value); }
void Statement::bind(int index, long long value) { sqlite3_bind_int64(stmt_, index, value); }
void Statement::bind(int index, double value) { sqlite3_bind_double(stmt_, index, value); }
void Statement::bind(int index, const std::string& value) {
    sqlite3_bind_text(stmt_, index, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
}
void Statement::bind(int index, const char* value) { bind(index, std::string(value)); }
void Statement::bind(int index, const DbValue& value) {
    std::visit([&](const auto& v) { bind(index, v); }, value);
}

bool Statement::step() {
    int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_ROW) return true;
    if (rc == SQLITE_DONE) return false;
    throw DbError(std::string("Błąd bazy danych: ") + sqlite3_errmsg(db_),
                  sqlite3_extended_errcode(db_));
}

void Statement::run() {
    while (step()) {
    }
}

int Statement::columnCount() const { return sqlite3_column_count(stmt_); }
bool Statement::isNull(int col) const { return sqlite3_column_type(stmt_, col) == SQLITE_NULL; }
long long Statement::getInt(int col) const { return sqlite3_column_int64(stmt_, col); }
double Statement::getDouble(int col) const { return sqlite3_column_double(stmt_, col); }
std::string Statement::getText(int col) const {
    const unsigned char* t = sqlite3_column_text(stmt_, col);
    return t ? reinterpret_cast<const char*>(t) : "";
}

Json Statement::rowToJson() const {
    Json row = Json::object();
    for (int i = 0; i < columnCount(); ++i) {
        std::string name = sqlite3_column_name(stmt_, i);
        switch (sqlite3_column_type(stmt_, i)) {
            case SQLITE_INTEGER: row[name] = getInt(i); break;
            case SQLITE_FLOAT: row[name] = getDouble(i); break;
            case SQLITE_NULL: row[name] = nullptr; break;
            default: row[name] = getText(i); break;
        }
    }
    return row;
}

// ---------------------------------------------------------------- Database

Database::Database(const std::string& path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::string msg = db_ ? sqlite3_errmsg(db_) : "brak pamięci";
        sqlite3_close(db_);
        db_ = nullptr;
        throw DbError("Nie można otworzyć bazy danych: " + msg, 1);
    }
    sqlite3_busy_timeout(db_, 5000);
    exec("PRAGMA foreign_keys = ON;");
    if (path != ":memory:") {
        exec("PRAGMA journal_mode = WAL;");    // lepsza wydajność zapisu i odczytu
        exec("PRAGMA synchronous = NORMAL;");
    }
}

Database::~Database() {
    if (db_) sqlite3_close(db_);
}

void Database::exec(const std::string& sql) {
    char* err = nullptr;
    int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        std::string msg = err ? err : "nieznany błąd";
        sqlite3_free(err);
        throw DbError("Błąd SQL: " + msg, rc);
    }
}

Statement Database::queryV(const std::string& sql, const std::vector<DbValue>& args) {
    Statement st(db_, sql);
    for (size_t i = 0; i < args.size(); ++i) st.bind(static_cast<int>(i + 1), args[i]);
    return st;
}

Json Database::queryJsonV(const std::string& sql, const std::vector<DbValue>& args) {
    Statement st = queryV(sql, args);
    return collect(st);
}

Json Database::collect(Statement& st) {
    Json arr = Json::array();
    while (st.step()) arr.push(st.rowToJson());
    return arr;
}

long long Database::lastInsertId() const { return sqlite3_last_insert_rowid(db_); }
int Database::changes() const { return sqlite3_changes(db_); }
