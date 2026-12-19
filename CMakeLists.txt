cmake_minimum_required(VERSION 3.16)

project(RedisServer CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(redis_server
    src/main.cpp
    src/CommandHandler.cpp
)

target_include_directories(redis_server PRIVATE src)
