cmake_minimum_required(VERSION 3.12)

project(optimizations)

set(CMAKE_CXX_STANDARD 23)

add_subdirectory(lib)

add_executable(${PROJECT_NAME} main.cpp)

target_link_libraries(${PROJECT_NAME} PRIVATE arg_parser)

target_compile_options(${PROJECT_NAME} PRIVATE
    -Wall
    -Wextra
    -Wconversion
    -Wsign-conversion
    -Wshadow
    -Wpedantic
    -Werror
    -Wdeprecated
)