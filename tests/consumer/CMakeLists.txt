cmake_minimum_required(VERSION 3.16)
project(Consumer LANGUAGES CXX)

find_package(UnitProfiler 0.1 CONFIG REQUIRED)
add_executable(profiled ../../example.cpp)
target_link_libraries(profiled PRIVATE UnitProfiler::UnitProfiler)
add_executable(disabled ../../example.cpp)
target_link_libraries(disabled PRIVATE UnitProfiler::Disabled)

add_executable(embedded embedded.cpp)
target_link_libraries(embedded PRIVATE UnitProfiler::UnitProfiler UnitProfiler::Recorder)
