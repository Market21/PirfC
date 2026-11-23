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
    src/pirfc.c
)

target_include_directories(pirfc PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Debug : désactive l'optimisation pour faciliter le pas-à-pas
set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O0 -g3")

# Emplacement de la crosse-compilation éventuelle :
# pour compiler directement sur le Pi, rien à faire,
# gcc/arm-linux-gnueabihf-gcc est détecté automatiquement.
