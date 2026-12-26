// Json.h - prosta reprezentacja danych JSON (tylko tworzenie odpowiedzi, bez parsowania).
// Wartość ma jeden z typów: null, bool, liczba całkowita, liczba rzeczywista, tekst, tablica, obiekt.
// Przykład:  Json j = Json::object();  j["nazwa"] = "Filtr";  j["cena"] = 39.9;  j.dump()
//            -> {"nazwa":"Filtr","cena":39.9}
// Projekt: Aplikacja internetowa do zarządzania asortymentem sklepu motoryzacyjnego
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

class Json {
public:
    enum class Type { Null, Bool, Int, Double, String, Array, Object };

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool v) : type_(Type::Bool), bool_(v) {}
    Json(double v) : type_(Type::Double), double_(v) {}
    Json(const char* v) : type_(Type::String), string_(v ? v : "") {}
    Json(const std::string& v) : type_(Type::String), string_(v) {}
    Json(std::string&& v) : type_(Type::String), string_(std::move(v)) {}

    // Liczby całkowite - osobny konstruktor dla każdego typu, aby kompilator
    // nie musiał zgadywać konwersji (np. size_t to na Windows unsigned long long)
    Json(int v) : type_(Type::Int), int_(v) {}
    Json(long v) : type_(Type::Int), int_(v) {}
    Json(long long v) : type_(Type::Int), int_(v) {}
    Json(unsigned v) : type_(Type::Int), int_(static_cast<long long>(v)) {}
    Json(unsigned long v) : type_(Type::Int), int_(static_cast<long long>(v)) {}
    Json(unsigned long long v) : type_(Type::Int), int_(static_cast<long long>(v)) {}

    static Json array() { Json j; j.type_ = Type::Array; return j; }
    static Json object() { Json j; j.type_ = Type::Object; return j; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    size_t size() const {
        return type_ == Type::Array ? items_.size() : (type_ == Type::Object ? keys_.size() : 0);
    }

    // Dostęp do pola obiektu (tworzy pole, jeśli nie istnieje)
    Json& operator[](const std::string& key) {
        if (type_ == Type::Null) type_ = Type::Object;
        for (size_t i = 0; i < keys_.size(); ++i)
            if (keys_[i] == key) return items_[i];
        keys_.push_back(key);
        items_.emplace_back();
        return items_.back();
    }

    // Dodanie elementu do tablicy
    void push(Json value) {
        if (type_ == Type::Null) type_ = Type::Array;
        items_.push_back(std::move(value));
    }

    std::string dump() const {
        std::string out;
        write(out);
        return out;
    }

    static std::string escape(const std::string& s) {
        std::string out;
        out.reserve(s.size() + 2);
        for (unsigned char c : s) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                        out += buf;
                    } else {
                        out += static_cast<char>(c);  // znaki UTF-8 przekazywane bez zmian
                    }
            }
        }
        return out;
    }

private:
    void write(std::string& out) const {
        switch (type_) {
            case Type::Null: out += "null"; break;
            case Type::Bool: out += bool_ ? "true" : "false"; break;
            case Type::Int: out += std::to_string(int_); break;
            case Type::Double: {
                if (!std::isfinite(double_)) { out += "null"; break; }
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.15g", double_);
                out += buf;
                break;
            }
            case Type::String: out += '"'; out += escape(string_); out += '"'; break;
            case Type::Array:
                out += '[';
                for (size_t i = 0; i < items_.size(); ++i) {
                    if (i) out += ',';
                    items_[i].write(out);
                }
                out += ']';
                break;
            case Type::Object:
                out += '{';
                for (size_t i = 0; i < keys_.size(); ++i) {
                    if (i) out += ',';
                    out += '"'; out += escape(keys_[i]); out += "\":";
                    items_[i].write(out);
                }
                out += '}';
                break;
        }
    }

    Type type_ = Type::Null;
    bool bool_ = false;
    long long int_ = 0;
    double double_ = 0.0;
    std::string string_;
    std::vector<std::string> keys_;  // klucze obiektu (kolejność zachowana)
    std::vector<Json> items_;        // wartości obiektu lub elementy tablicy
};
