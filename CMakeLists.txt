# Minimum CMake version required
cmake_minimum_required(VERSION 3.16)

# Project name and language
project(RedisServer CXX)

# Enforce C++20 across the project
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Define your executable and list all .cpp files
add_executable(redis_server
    src/main.cpp
)

target_include_directories(redis_server PRIVATE src)
