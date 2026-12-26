// VinDecoder.cpp - implementacja analizy numeru VIN
#include "VinDecoder.h"

#include <cctype>
#include <ctime>
#include <stdexcept>

namespace {

// Kolejność znaków stosowana przy przydziale zakresów WMI (A-Z bez I, O, Q, potem 1-9, 0)
const std::string kOrder = "ABCDEFGHJKLMNPRSTUVWXYZ1234567890";

int orderIndex(char c) {
    size_t p = kOrder.find(c);
    return p == std::string::npos ? -1 : static_cast<int>(p);
}

// Czy drugi znak WMI mieści się w zakresie [from, to]
bool inRange(char c, char from, char to) {
    int i = orderIndex(c);
    return i >= orderIndex(from) && i <= orderIndex(to);
}

struct CountryRange {
    char first;
    char from;
    char to;
    const char* country;
};

// Wybrane przydziały kodów krajów (SAE / ISO 3780)
const CountryRange kCountries[] = {
    {'S', 'A', 'M', "Wielka Brytania"}, {'S', 'N', 'T', "Niemcy"},   {'S', 'U', 'Z', "Polska"},
    {'T', 'A', 'H', "Szwajcaria"},      {'T', 'J', 'P', "Czechy"},   {'T', 'R', 'V', "Węgry"},
    {'T', 'W', '1', "Portugalia"},      {'U', 'H', 'M', "Dania"},    {'U', 'N', 'T', "Irlandia"},
    {'U', 'U', 'Z', "Rumunia"},         {'U', '5', '7', "Słowacja"}, {'V', 'A', 'E', "Austria"},
    {'V', 'F', 'R', "Francja"},         {'V', 'S', 'W', "Hiszpania"}, {'V', 'X', '2', "Serbia"},
    {'V', '3', '5', "Chorwacja"},       {'W', 'A', '0', "Niemcy"},   {'X', 'L', 'R', "Holandia"},
    {'X', 'S', 'W', "Rosja"},           {'Y', 'A', 'E', "Belgia"},   {'Y', 'F', 'K', "Finlandia"},
    {'Y', 'S', 'W', "Szwecja"},         {'Z', 'A', 'R', "Włochy"},   {'J', 'A', '0', "Japonia"},
    {'K', 'L', 'R', "Korea Południowa"}, {'L', 'A', '0', "Chiny"},   {'M', 'A', 'E', "Indie"},
    {'M', 'F', 'K', "Indonezja"},       {'M', 'L', 'R', "Tajlandia"}, {'N', 'L', 'R', "Turcja"},
    {'1', 'A', '0', "USA"},             {'4', 'A', '0', "USA"},      {'5', 'A', '0', "USA"},
    {'2', 'A', '0', "Kanada"},          {'3', 'A', 'W', "Meksyk"},   {'9', 'A', 'E', "Brazylia"},
};

}  // namespace

std::string VinDecoder::normalize(const std::string& input) {
    std::string out;
    for (unsigned char c : input) {
        if (c == ' ' || c == '-' || c == '\t' || c == '\r' || c == '\n') continue;
        out += static_cast<char>(std::toupper(c));
    }
    return out;
}

std::string VinDecoder::validate(const std::string& vin) {
    if (vin.empty()) return "Podaj numer VIN";
    if (vin.size() != 17)
        return "Numer VIN musi mieć dokładnie 17 znaków (wprowadzono " + std::to_string(vin.size()) + ")";
    for (size_t i = 0; i < vin.size(); ++i) {
        char c = vin[i];
        if (c == 'I' || c == 'O' || c == 'Q')
            return std::string("Znak '") + c + "' na pozycji " + std::to_string(i + 1) +
                   " nie występuje w numerach VIN (litery I, O, Q są zabronione)";
        if (transliterate(c) < 0)
            return "Niedozwolony znak na pozycji " + std::to_string(i + 1);
    }
    return "";
}

int VinDecoder::transliterate(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    switch (c) {
        case 'A': case 'J': return 1;
        case 'B': case 'K': case 'S': return 2;
        case 'C': case 'L': case 'T': return 3;
        case 'D': case 'M': case 'U': return 4;
        case 'E': case 'N': case 'V': return 5;
        case 'F': case 'W': return 6;
        case 'G': case 'P': case 'X': return 7;
        case 'H': case 'Y': return 8;
        case 'R': case 'Z': return 9;
        default: return -1;  // I, O, Q i inne znaki
    }
}

char VinDecoder::computeCheckDigit(const std::string& vin) {
    static const int weights[17] = {8, 7, 6, 5, 4, 3, 2, 10, 0, 9, 8, 7, 6, 5, 4, 3, 2};
    int sum = 0;
    for (size_t i = 0; i < 17 && i < vin.size(); ++i) sum += transliterate(vin[i]) * weights[i];
    int r = sum % 11;
    return r == 10 ? 'X' : static_cast<char>('0' + r);
}

int VinDecoder::decodeModelYear(char code, int referenceYear, int* alternative) {
    // Kody roku powtarzają się co 30 lat: A=1980/2010, ..., Y=2000/2030, 1=2001/2031, ..., 9=2009/2039
    static const std::string codes = "ABCDEFGHJKLMNPRSTVWXY123456789";
    size_t idx = codes.find(code);
    if (alternative) *alternative = 0;
    if (idx == std::string::npos) return 0;

    int older = 1980 + static_cast<int>(idx);
    int newer = older + 30;
    // Wybieramy najpóźniejszy rok, który nie wykracza poza przyszły rok modelowy
    if (newer <= referenceYear + 1) {
        if (alternative) *alternative = older;
        return newer;
    }
    if (alternative) *alternative = newer;
    return older;
}

void VinDecoder::regionAndCountry(const std::string& wmi, std::string& region, std::string& country) {
    region = "Nieznany";
    country = "Nieznany";
    if (wmi.size() < 2) return;
    char a = wmi[0], b = wmi[1];

    if (a >= 'A' && a <= 'H') region = "Afryka";
    else if (a >= 'J' && a <= 'R') region = "Azja";
    else if (a >= 'S' && a <= 'Z') region = "Europa";
    else if (a >= '1' && a <= '5') region = "Ameryka Północna";
    else if (a == '6' || a == '7') region = "Oceania";
    else if (a == '8' || a == '9' || a == '0') region = "Ameryka Południowa";

    for (const auto& r : kCountries) {
        if (r.first == a && inRange(b, r.from, r.to)) {
            country = r.country;
            return;
        }
    }
}

bool VinDecoder::matchesPattern(const std::string& vds, const std::string& pattern) {
    if (pattern.empty() || pattern.size() > vds.size()) return false;
    for (size_t i = 0; i < pattern.size(); ++i)
        if (pattern[i] != '*' && pattern[i] != vds[i]) return false;
    return true;
}

VinInfo VinDecoder::decode(const std::string& input, int referenceYear) {
    std::string vin = normalize(input);
    std::string error = validate(vin);
    if (!error.empty()) throw std::invalid_argument(error);

    VinInfo info;
    info.vin = vin;
    info.wmi = vin.substr(0, 3);
    info.vds = vin.substr(3, 6);
    info.vis = vin.substr(9, 8);
    regionAndCountry(info.wmi, info.region, info.country);
    info.yearCode = vin[9];
    info.modelYear = decodeModelYear(vin[9], referenceYear, &info.alternativeYear);
    info.plantCode = vin[10];
    info.serialNumber = vin.substr(11);
    info.checkDigit = vin[8];
    info.expectedCheckDigit = computeCheckDigit(vin);
    info.checkDigitValid = info.checkDigit == info.expectedCheckDigit;
    return info;
}

int VinDecoder::currentYear() {
    std::time_t now = std::time(nullptr);
    std::tm tmValue{};
#ifdef _WIN32
    localtime_s(&tmValue, &now);
#else
    localtime_r(&now, &tmValue);
#endif
    return tmValue.tm_year + 1900;
}
