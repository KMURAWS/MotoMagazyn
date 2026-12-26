// Security.h - funkcje kryptograficzne i bezpieczeństwa:
// SHA-256, HMAC-SHA256, PBKDF2 (hashowanie haseł), bezpieczne losowanie tokenów sesji.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace security {

using Bytes = std::vector<std::uint8_t>;

Bytes sha256(const std::uint8_t* data, size_t len);
Bytes sha256(const std::string& data);
Bytes hmacSha256(const Bytes& key, const Bytes& message);
Bytes pbkdf2Sha256(const std::string& password, const Bytes& salt, unsigned iterations,
                   size_t keyLength);

std::string toHex(const Bytes& data);
Bytes fromHex(const std::string& hex);
Bytes toBytes(const std::string& s);

// Kryptograficznie bezpieczne liczby losowe (BCryptGenRandom / /dev/urandom)
Bytes randomBytes(size_t count);

// Token sesji: 32 losowe bajty zapisane szesnastkowo (64 znaki)
std::string generateToken();

// Hash tokenu przechowywany w bazie (sam token nie jest zapisywany)
std::string hashToken(const std::string& token);

// Format zapisu hasła: pbkdf2$<iteracje>$<sól hex>$<hash hex>
std::string hashPassword(const std::string& password);
bool verifyPassword(const std::string& password, const std::string& stored);

// Porównanie odporne na ataki czasowe
bool constantTimeEquals(const std::string& a, const std::string& b);

// Zwraca opis problemu albo pusty tekst, gdy hasło jest wystarczająco silne
std::string checkPasswordStrength(const std::string& password);

constexpr unsigned kPbkdf2Iterations = 20000;

}  // namespace security
