cmake_minimum_required(VERSION 3.22.1)
project("x1on4ik")

add_library(x1on4ik SHARED native-lib.cpp)
add_executable(reader reader.cpp)

find_library(log-lib log)
target_link_libraries(x1on4ik ${log-lib})
