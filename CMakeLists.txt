cmake_minimum_required(VERSION 3.20)

project(support_bot VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(CURL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(nlohmann_json 3.10.5 REQUIRED)

add_executable(support_bot
    src/main.cpp
    src/config.cpp
    src/database.cpp
    src/telegram_client.cpp
    src/support_bot.cpp
)

target_include_directories(support_bot PRIVATE include)

target_link_libraries(support_bot PRIVATE
    CURL::libcurl
    SQLite::SQLite3
    nlohmann_json::nlohmann_json
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(support_bot PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )
endif()

install(TARGETS support_bot RUNTIME DESTINATION bin)
