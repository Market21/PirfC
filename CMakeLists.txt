cmake_minimum_required(VERSION 3.13)

project(PirfC
    VERSION 0.1.0
    DESCRIPTION "Base de projet C pour Raspberry Pi (Model B Rev 2)"
    LANGUAGES C
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Avertisseurs raisonnables pour un projet embarqué
add_compile_options(
    -Wall
    -Wextra
    -Wpedantic
    -O2
)

add_executable(pirfc
    src/main.c
    src/chacon.c
    src/console.c
    src/mcz_frame.c
    src/mode_web.c
    src/modes_test.c
    src/mqtt.c
    src/oled.c
    src/outils.c
    src/pirfc.c
    src/regul.c
    src/signal.c
)

target_include_directories(pirfc PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# DHT11 : accès GPIO via le daemon pigpiod (paquets pigpio + libpigpio-dev).
target_link_libraries(pirfc PRIVATE pigpiod_if2)

# MQTT : échanges avec la page web via le broker mosquitto local
# (paquet libmosquitto-dev à installer sur le Pi).
find_library(MOSQUITTO_LIB mosquitto)
if(NOT MOSQUITTO_LIB)
    message(FATAL_ERROR "libmosquitto introuvable : installez libmosquitto-dev (sudo apt install libmosquitto-dev)")
endif()
target_link_libraries(pirfc PRIVATE ${MOSQUITTO_LIB})

# nanosleep()/sleep() : déclarations POSIX requises avec -std=c11 strict.
target_compile_definitions(pirfc PRIVATE _POSIX_C_SOURCE=200809L)

# Debug : désactive l'optimisation pour faciliter le pas-à-pas
set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O0 -g3")

# Emplacement de la crosse-compilation éventuelle :
# pour compiler directement sur le Pi, rien à faire,
# gcc/arm-linux-gnueabihf-gcc est détecté automatiquement.

# Tests unitaires du module regul (hors build par défaut) :
#   cmake -DPIRFC_BUILD_TESTS=ON .. && ctest
option(PIRFC_BUILD_TESTS "Compiler les tests unitaires" OFF)
if(PIRFC_BUILD_TESTS)
    add_executable(pirfc_test_regul
        tests/test_regul.c
        src/regul.c
    )
    target_include_directories(pirfc_test_regul PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    enable_testing()
    add_test(NAME regul COMMAND pirfc_test_regul)
endif()
