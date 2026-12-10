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

add_library(chat_common
    common/framing.cpp
    common/protocol.cpp
    common/socket.cpp
)
target_include_directories(chat_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_common PUBLIC nlohmann_json::nlohmann_json)
target_compile_options(chat_common PRIVATE -Wall -Wextra -Wpedantic)

add_executable(chat_server server/main.cpp)
target_link_libraries(chat_server PRIVATE chat_common)
target_compile_options(chat_server PRIVATE -Wall -Wextra -Wpedantic)

add_executable(chat_client client/main.cpp)
target_link_libraries(chat_client PRIVATE chat_common Threads::Threads)
target_compile_options(chat_client PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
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
endif()
