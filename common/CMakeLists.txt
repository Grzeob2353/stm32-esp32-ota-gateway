cmake_minimum_required(VERSION 3.16)
project(gateway_common C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(gateway_proto STATIC
    src/crc16.c
    src/proto.c
)

target_include_directories(gateway_proto PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_options(gateway_proto PRIVATE
    -Wall -Wextra -Werror
)

if(CMAKE_PROJECT_NAME STREQUAL PROJECT_NAME)
    enable_testing()
    add_executable(test_proto tests/test_proto.c)
    target_link_libraries(test_proto PRIVATE gateway_proto)
    target_compile_options(test_proto PRIVATE -Wall -Wextra -Werror)
    add_test(NAME proto_unit_tests COMMAND test_proto)
endif()
