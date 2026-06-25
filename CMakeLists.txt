cmake_minimum_required(VERSION 3.20)

project(support_bot VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Optimize plain `cmake -S . -B build` invocations by default; Docker/CI still
# pass an explicit -DCMAKE_BUILD_TYPE.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(SUPPORT_BOT_WERROR "Treat compiler warnings as errors" OFF)
option(SUPPORT_BOT_TESTS "Build unit tests" ON)

find_package(CURL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(nlohmann_json 3.10.5 REQUIRED)

# Warning flags shared by every target in the project.
add_library(support_bot_warnings INTERFACE)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(support_bot_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )
    if(SUPPORT_BOT_WERROR)
        target_compile_options(support_bot_warnings INTERFACE -Werror)
    endif()
endif()

# Logic with no I/O dependencies, reused by the bot and the test runner.
add_library(support_bot_core STATIC
    src/config.cpp
    src/database.cpp
    src/text_utils.cpp
)
target_include_directories(support_bot_core PUBLIC include)
target_link_libraries(support_bot_core
    PUBLIC SQLite::SQLite3 nlohmann_json::nlohmann_json
    PRIVATE support_bot_warnings
)

add_executable(support_bot
    src/main.cpp
    src/telegram_client.cpp
    src/support_bot.cpp
)
target_link_libraries(support_bot PRIVATE
    support_bot_core
    support_bot_warnings
    CURL::libcurl
)

install(TARGETS support_bot RUNTIME DESTINATION bin)

if(SUPPORT_BOT_TESTS)
    enable_testing()
    add_executable(unit_tests tests/unit_tests.cpp)
    target_link_libraries(unit_tests PRIVATE support_bot_core support_bot_warnings)
    add_test(NAME unit_tests COMMAND unit_tests)
endif()
