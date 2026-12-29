cmake_minimum_required(VERSION 3.16)
project(kiolec VERSION 2.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(KIOLEC_CORE_WARN_FLAGS
    -Wall
    -Wextra
    -Werror
    -Wdouble-promotion
    -Wshadow
    -Wstrict-prototypes
)

add_library(kiolec_static STATIC src/kiolec.c)
target_include_directories(kiolec_static PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_options(kiolec_static PRIVATE ${KIOLEC_CORE_WARN_FLAGS})
set_target_properties(kiolec_static PROPERTIES OUTPUT_NAME kiolec)
target_link_libraries(kiolec_static PUBLIC m)

add_library(kiolec_shared SHARED src/kiolec.c)
target_include_directories(kiolec_shared PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_options(kiolec_shared PRIVATE ${KIOLEC_CORE_WARN_FLAGS})
set_target_properties(kiolec_shared PROPERTIES OUTPUT_NAME kiolec SOVERSION 2 VERSION 2.0.0)
target_link_libraries(kiolec_shared PUBLIC m)

add_executable(kiolec_cli tools/kiolec_cli.c)
set_target_properties(kiolec_cli PROPERTIES OUTPUT_NAME kiolec)
target_compile_options(kiolec_cli PRIVATE -Wall -Wextra -Werror)
target_link_libraries(kiolec_cli PRIVATE kiolec_static m)

enable_testing()
add_executable(test_kiolec tests/test_kiolec.c)
target_compile_options(test_kiolec PRIVATE -Wall -Wextra -Werror)
target_link_libraries(test_kiolec PRIVATE kiolec_static m)
add_test(NAME kiolec_c11_tests COMMAND test_kiolec)
