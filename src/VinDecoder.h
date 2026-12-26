// VinDecoder.h - analiza numeru VIN (ISO 3779 / ISO 3780)
//
// Budowa numeru VIN (17 znaków):
//   pozycje 1-3   WMI  - światowy kod producenta
//   pozycje 4-9   VDS  - opis pojazdu (model, nadwozie, silnik); poz. 9 = cyfra kontrolna (USA)
//   pozycje 10-17 VIS  - identyfikator pojazdu; poz. 10 = rok modelowy, poz. 11 = fabryka
#pragma once

#include <string>

struct VinInfo {
    std::string vin;
    std::string wmi;            // poz. 1-3
    std::string vds;            // poz. 4-9
    std::string vis;            // poz. 10-17
    std::string region;         // kontynent
    std::string country;        // kraj produkcji
    char yearCode = ' ';        // poz. 10
    int modelYear = 0;          // najbardziej prawdopodobny rok modelowy
    int alternativeYear = 0;    // drugi możliwy rok (kody powtarzają się co 30 lat)
    char plantCode = ' ';       // poz. 11
    std::string serialNumber;   // poz. 12-17
    char checkDigit = ' ';      // znak na poz. 9
    char expectedCheckDigit = ' ';
    bool checkDigitValid = false;
};

class VinDecoder {
public:
    // Usunięcie spacji/myślników i zamiana na wielkie litery
    static std::string normalize(const std::string& input);

    // Walidacja formatu. Zwraca pusty tekst albo opis błędu.
    static std::string validate(const std::string& vin);

    // Wartość liczbowa znaku wg tabeli transliteracji ISO 3779 (-1 dla znaku niedozwolonego)
    static int transliterate(char c);

    // Cyfra kontrolna (poz. 9) - obowiązkowa w Ameryce Północnej, w Europie opcjonalna
    static char computeCheckDigit(const std::string& vin);

    // Dekodowanie roku modelowego z poz. 10; referenceYear = bieżący rok
    static int decodeModelYear(char code, int referenceYear, int* alternative = nullptr);

    // Region i kraj na podstawie dwóch pierwszych znaków WMI
    static void regionAndCountry(const std::string& wmi, std::string& region, std::string& country);

    // Dopasowanie sekcji VDS do wzorca, gdzie '*' oznacza dowolny znak, np. "***AU*"
    static bool matchesPattern(const std::string& vds, const std::string& pattern);

    // Pełna analiza; zgłasza std::invalid_argument dla nieprawidłowego VIN
    static VinInfo decode(const std::string& vin, int referenceYear);

    static int currentYear();
};
