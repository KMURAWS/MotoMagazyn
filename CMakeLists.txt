cmake_minimum_required(VERSION 3.16)
project(MotoMagazyn LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Wszystkie programy trafiają do jednego katalogu "bin" (niezależnie od konfiguracji Debug/Release)
set(OUTPUT_DIR "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER ${cfg} CFG)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${CFG} "${OUTPUT_DIR}")
endforeach()

# ------------------------------------------------------------------ SQLite
# Windows / Visual Studio: pliki sqlite3.c i sqlite3.h należy umieścić w external/sqlite
# (pobrane ze strony https://www.sqlite.org/download.html - "sqlite-amalgamation").
if(EXISTS "${CMAKE_SOURCE_DIR}/external/sqlite/sqlite3.c")
    add_library(sqlite3 STATIC external/sqlite/sqlite3.c)
    target_include_directories(sqlite3 PUBLIC external/sqlite)
    target_compile_definitions(sqlite3 PRIVATE SQLITE_THREADSAFE=1 SQLITE_DEFAULT_FOREIGN_KEYS=1 _CRT_SECURE_NO_WARNINGS)
    set(SQLITE_TARGET sqlite3)
else()
    find_package(SQLite3 QUIET)
    if(NOT SQLite3_FOUND)
        message(FATAL_ERROR
            "\nNie znaleziono biblioteki SQLite!\n"
            "Pobierz 'sqlite-amalgamation-XXXXXXX.zip' ze strony https://www.sqlite.org/download.html\n"
            "i skopiuj pliki sqlite3.c oraz sqlite3.h do katalogu external/sqlite\n")
    endif()
    set(SQLITE_TARGET SQLite::SQLite3)
endif()

# ------------------------------------------------------------------ logika aplikacji
add_library(motomagazyn_core STATIC
    src/HttpServer.cpp
    src/Database.cpp
    src/Security.cpp
    src/VinDecoder.cpp
    src/Schema.cpp
    src/Api.cpp
    src/ApiProducts.cpp
    src/ApiVin.cpp
    src/ApiDictionaries.cpp
)
target_include_directories(motomagazyn_core PUBLIC src)
target_link_libraries(motomagazyn_core PUBLIC ${SQLITE_TARGET})

if(WIN32)
    target_link_libraries(motomagazyn_core PUBLIC ws2_32 bcrypt)
    target_compile_definitions(motomagazyn_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0601)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(motomagazyn_core PUBLIC Threads::Threads)
endif()

if(MSVC)
    # /utf-8 - kod źródłowy i napisy w UTF-8 (polskie znaki)
    target_compile_options(motomagazyn_core PUBLIC /utf-8 /W3 /EHsc)
    target_compile_definitions(motomagazyn_core PUBLIC _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(motomagazyn_core PRIVATE -Wall -Wextra)
endif()

# ------------------------------------------------------------------ program serwera
add_executable(MotoMagazyn src/main.cpp)
target_link_libraries(MotoMagazyn PRIVATE motomagazyn_core)

# Kopiowanie plików strony (katalog web) obok pliku .exe przy każdej kompilacji
# (także wtedy, gdy zmieniono tylko pliki HTML/CSS/JS)
add_custom_target(KopiujStrone ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/web" "${OUTPUT_DIR}/web"
    COMMENT "Kopiowanie plików strony do katalogu programu")
add_dependencies(MotoMagazyn KopiujStrone)

# ------------------------------------------------------------------ testy jednostkowe
enable_testing()
add_executable(Testy tests/tests.cpp)
target_link_libraries(Testy PRIVATE motomagazyn_core)
add_test(NAME TestyJednostkowe COMMAND Testy)
