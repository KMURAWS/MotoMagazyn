// Security.cpp - implementacja SHA-256 (FIPS 180-4), HMAC (RFC 2104), PBKDF2 (RFC 8018)
#include "Security.h"

#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <bcrypt.h>
  #pragma comment(lib, "bcrypt.lib")
#endif

namespace security {

namespace {

const std::uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void processBlock(const std::uint8_t* block, std::uint32_t h[8]) {
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i)
        w[i] = (std::uint32_t(block[i * 4]) << 24) | (std::uint32_t(block[i * 4 + 1]) << 16) |
               (std::uint32_t(block[i * 4 + 2]) << 8) | std::uint32_t(block[i * 4 + 3]);
    for (int i = 16; i < 64; ++i) {
        std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
        std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        std::uint32_t ch = (e & f) ^ (~e & g);
        std::uint32_t t1 = hh + S1 + ch + K[i] + w[i];
        std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        std::uint32_t t2 = S0 + maj;
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

}  // namespace

Bytes sha256(const std::uint8_t* data, size_t len) {
    std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                          0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    size_t full = len / 64;
    for (size_t i = 0; i < full; ++i) processBlock(data + i * 64, h);

    // Dopełnienie (padding): bit 1, zera, długość wiadomości w bitach (64 bity)
    std::uint8_t tail[128] = {0};
    size_t rest = len % 64;
    for (size_t i = 0; i < rest; ++i) tail[i] = data[full * 64 + i];
    tail[rest] = 0x80;
    size_t tailLen = rest < 56 ? 64 : 128;
    std::uint64_t bits = static_cast<std::uint64_t>(len) * 8;
    for (int i = 0; i < 8; ++i) tail[tailLen - 1 - i] = static_cast<std::uint8_t>(bits >> (8 * i));
    processBlock(tail, h);
    if (tailLen == 128) processBlock(tail + 64, h);

    Bytes out(32);
    for (int i = 0; i < 8; ++i) {
        out[i * 4] = static_cast<std::uint8_t>(h[i] >> 24);
        out[i * 4 + 1] = static_cast<std::uint8_t>(h[i] >> 16);
        out[i * 4 + 2] = static_cast<std::uint8_t>(h[i] >> 8);
        out[i * 4 + 3] = static_cast<std::uint8_t>(h[i]);
    }
    return out;
}

Bytes sha256(const std::string& data) {
    return sha256(reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
}

Bytes hmacSha256(const Bytes& key, const Bytes& message) {
    const size_t blockSize = 64;
    Bytes k = key.size() > blockSize ? sha256(key.data(), key.size()) : key;
    k.resize(blockSize, 0);

    Bytes inner(blockSize), outer(blockSize);
    for (size_t i = 0; i < blockSize; ++i) {
        inner[i] = k[i] ^ 0x36;
        outer[i] = k[i] ^ 0x5c;
    }
    inner.insert(inner.end(), message.begin(), message.end());
    Bytes innerHash = sha256(inner.data(), inner.size());
    outer.insert(outer.end(), innerHash.begin(), innerHash.end());
    return sha256(outer.data(), outer.size());
}

Bytes pbkdf2Sha256(const std::string& password, const Bytes& salt, unsigned iterations,
                   size_t keyLength) {
    Bytes key = toBytes(password);
    Bytes result;
    for (std::uint32_t block = 1; result.size() < keyLength; ++block) {
        Bytes msg = salt;
        msg.push_back(static_cast<std::uint8_t>(block >> 24));
        msg.push_back(static_cast<std::uint8_t>(block >> 16));
        msg.push_back(static_cast<std::uint8_t>(block >> 8));
        msg.push_back(static_cast<std::uint8_t>(block));
        Bytes u = hmacSha256(key, msg);
        Bytes t = u;
        for (unsigned i = 1; i < iterations; ++i) {
            u = hmacSha256(key, u);
            for (size_t j = 0; j < t.size(); ++j) t[j] ^= u[j];
        }
        result.insert(result.end(), t.begin(), t.end());
    }
    result.resize(keyLength);
    return result;
}

std::string toHex(const Bytes& data) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(data.size() * 2);
    for (std::uint8_t b : data) {
        out += digits[b >> 4];
        out += digits[b & 0x0F];
    }
    return out;
}

Bytes fromHex(const std::string& hex) {
    if (hex.size() % 2 != 0) throw std::invalid_argument("Nieprawidłowy zapis szesnastkowy");
    Bytes out;
    for (size_t i = 0; i < hex.size(); i += 2)
        out.push_back(static_cast<std::uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    return out;
}

Bytes toBytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

Bytes randomBytes(size_t count) {
    Bytes out(count);
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, out.data(), static_cast<ULONG>(count),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        throw std::runtime_error("Błąd generatora liczb losowych");
#else
    std::ifstream urandom("/dev/urandom", std::ios::binary);
    if (!urandom.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(count)))
        throw std::runtime_error("Błąd generatora liczb losowych");
#endif
    return out;
}

std::string generateToken() { return toHex(randomBytes(32)); }

std::string hashToken(const std::string& token) { return toHex(sha256(token)); }

std::string hashPassword(const std::string& password) {
    Bytes salt = randomBytes(16);
    Bytes hash = pbkdf2Sha256(password, salt, kPbkdf2Iterations, 32);
    return "pbkdf2$" + std::to_string(kPbkdf2Iterations) + "$" + toHex(salt) + "$" + toHex(hash);
}

bool verifyPassword(const std::string& password, const std::string& stored) {
    // Rozbiór formatu pbkdf2$iteracje$sol$hash
    std::vector<std::string> parts;
    std::stringstream ss(stored);
    std::string part;
    while (std::getline(ss, part, '$')) parts.push_back(part);
    if (parts.size() != 4 || parts[0] != "pbkdf2") return false;
    try {
        unsigned iterations = static_cast<unsigned>(std::stoul(parts[1]));
        Bytes salt = fromHex(parts[2]);
        Bytes expected = fromHex(parts[3]);
        Bytes actual = pbkdf2Sha256(password, salt, iterations, expected.size());
        return constantTimeEquals(toHex(actual), parts[3]);
    } catch (...) {
        return false;
    }
}

bool constantTimeEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

std::string checkPasswordStrength(const std::string& password) {
    if (password.size() < 8) return "Hasło musi mieć co najmniej 8 znaków";
    if (password.size() > 128) return "Hasło jest zbyt długie";
    bool letter = false, digit = false;
    for (unsigned char c : password) {
        if (std::isalpha(c) || c >= 0x80) letter = true;
        if (std::isdigit(c)) digit = true;
    }
    if (!letter || !digit) return "Hasło musi zawierać co najmniej jedną literę i jedną cyfrę";
    return "";
}

}  // namespace security
