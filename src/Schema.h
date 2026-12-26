// Schema.h - tworzenie struktury bazy danych i danych demonstracyjnych
#pragma once

#include "Database.h"

namespace schema {

// Tworzy tabele i indeksy (jeżeli nie istnieją)
void create(Database& db);

// Wypełnia bazę przykładowymi danymi, jeśli jest pusta. Zwraca true, gdy dodano dane.
bool seedDemoData(Database& db);

// Eksport zawartości bazy do JSON (bez haseł) - dane dla wersji statycznej (GitHub Pages)
Json exportJson(Database& db);

}  // namespace schema
