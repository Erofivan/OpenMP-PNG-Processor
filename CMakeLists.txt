cmake_minimum_required(VERSION 3.12)

project(optimizations)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fopenmp")

option(USE_STATIC_SCHEDULE "Set schedule at compile time for submission" OFF)

if(USE_STATIC_SCHEDULE)
    set(COMPILE_TIME_SCHEDULE_KIND "static" CACHE STRING "Compile-time schedule kind (static/dynamic)")
    set(COMPILE_TIME_CHUNK_SIZE 0 CACHE STRING "Compile-time schedule chunk size")

    message(STATUS "Compiling with hardcoded schedule: ${COMPILE_TIME_SCHEDULE_KIND}, chunk: ${COMPILE_TIME_CHUNK_SIZE}")

    target_compile_definitions(${PROJECT_NAME} PRIVATE
        SCHEDULE_KIND=${COMPILE_TIME_SCHEDULE_KIND}
        SCHEDULE_CHUNK_SIZE=${COMPILE_TIME_CHUNK_SIZE}
    )
endif()

add_subdirectory(lib)
add_executable(${PROJECT_NAME} main.cpp)

target_link_libraries(${PROJECT_NAME} PRIVATE arg_parser)