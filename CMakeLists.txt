cmake_minimum_required(VERSION 3.16)
project(chatapp VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Build on Linux or inside Ubuntu/WSL2. See docs/BUILD.md.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(nlohmann_json 3.2.0 REQUIRED)
find_package(Threads REQUIRED)
find_package(SQLite3 3.24 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium>=1.0.15)

add_library(chat_common
    common/framing.cpp
    common/protocol.cpp
    common/socket.cpp
)
target_include_directories(chat_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_common PUBLIC nlohmann_json::nlohmann_json)
target_compile_options(chat_common PRIVATE -Wall -Wextra -Wpedantic)

add_library(chat_accounts
    server/auth/password.cpp
    server/storage/account_store.cpp
)
target_include_directories(chat_accounts PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_accounts PRIVATE SQLite::SQLite3 PkgConfig::SODIUM Threads::Threads)
target_compile_options(chat_accounts PRIVATE -Wall -Wextra -Wpedantic)

add_executable(seed_users tools/seed_users.cpp)
target_link_libraries(seed_users PRIVATE chat_accounts)
target_compile_options(seed_users PRIVATE -Wall -Wextra -Wpedantic)

add_library(chat_sessions server/sessions/session_registry.cpp)
target_include_directories(chat_sessions PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(chat_sessions PRIVATE -Wall -Wextra -Wpedantic)

add_library(chat_auth server/auth/auth_worker.cpp)
target_include_directories(chat_auth PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_auth PUBLIC chat_common chat_sessions chat_accounts Threads::Threads PRIVATE PkgConfig::SODIUM)
target_compile_options(chat_auth PRIVATE -Wall -Wextra -Wpedantic)

add_executable(chat_server server/main.cpp)
add_library(chat_private server/private_chat/private_chat.cpp)
target_include_directories(chat_private PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_private PUBLIC chat_common PRIVATE PkgConfig::SODIUM)
target_compile_options(chat_private PRIVATE -Wall -Wextra -Wpedantic)
add_library(chat_history server/storage/history_worker.cpp)
target_include_directories(chat_history PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_history PUBLIC chat_common Threads::Threads PRIVATE SQLite::SQLite3)
target_compile_options(chat_history PRIVATE -Wall -Wextra -Wpedantic)

target_link_libraries(chat_server PRIVATE chat_auth chat_private chat_history)
target_compile_options(chat_server PRIVATE -Wall -Wextra -Wpedantic)

add_executable(chat_client client/main.cpp)
target_link_libraries(chat_client PRIVATE chat_common Threads::Threads)
target_compile_options(chat_client PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
    add_executable(private_chat_tests tests/private_chat_tests.cpp)
    target_link_libraries(private_chat_tests PRIVATE chat_private)
    target_compile_options(private_chat_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME private_chat COMMAND private_chat_tests)
    add_executable(auth_worker_tests tests/auth_worker_tests.cpp)
    target_link_libraries(auth_worker_tests PRIVATE chat_auth)
    target_compile_options(auth_worker_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME auth_worker COMMAND auth_worker_tests)
    set_tests_properties(auth_worker PROPERTIES TIMEOUT 25)
    add_executable(session_tests tests/session_tests.cpp)
    target_link_libraries(session_tests PRIVATE chat_sessions)
    target_compile_options(session_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME sessions COMMAND session_tests)
    add_executable(framing_tests tests/framing_tests.cpp)
    target_link_libraries(framing_tests PRIVATE chat_common)
    target_compile_options(framing_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME framing COMMAND framing_tests)

    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME tcp_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py
            --server $<TARGET_FILE:chat_server>
            --client $<TARGET_FILE:chat_client>)
    set_tests_properties(tcp_integration PROPERTIES TIMEOUT 40)

    add_executable(account_tests tests/account_tests.cpp)
    target_link_libraries(account_tests PRIVATE chat_accounts)
    target_compile_options(account_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME accounts COMMAND account_tests)
    set_tests_properties(accounts PROPERTIES TIMEOUT 30)

    add_test(NAME seed_users_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/seed_users_integration.py
            --seed $<TARGET_FILE:seed_users>)
    set_tests_properties(seed_users_integration PROPERTIES TIMEOUT 60)

    add_test(NAME authentication
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/auth_integration.py
            --server $<TARGET_FILE:chat_server> --client $<TARGET_FILE:chat_client>
            --seed $<TARGET_FILE:seed_users>)
    set_tests_properties(authentication PROPERTIES TIMEOUT 45)
    add_test(NAME private_chat_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/private_chat_integration.py
            --server $<TARGET_FILE:chat_server> --client $<TARGET_FILE:chat_client>
            --seed $<TARGET_FILE:seed_users>)
    set_tests_properties(private_chat_integration PROPERTIES TIMEOUT 60)
    add_test(NAME history_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/history_integration.py
            --server $<TARGET_FILE:chat_server> --seed $<TARGET_FILE:seed_users>)
    set_tests_properties(history_integration PROPERTIES TIMEOUT 60)
endif()
