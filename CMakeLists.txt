cmake_minimum_required(VERSION 3.16)
project(UnitProfiler LANGUAGES CXX)

option(UNITPROF_ENABLE "Enable MPI profiling" ON)

find_package(MPI REQUIRED COMPONENTS CXX)

add_library(unitprof INTERFACE)
target_include_directories(unitprof INTERFACE include)
target_compile_features(unitprof INTERFACE cxx_std_17)
target_link_libraries(unitprof INTERFACE MPI::MPI_CXX)



if(UNITPROF_ENABLE)
  add_library(unitprof_runtime STATIC src/profiler.cpp)
  target_include_directories(unitprof_runtime PRIVATE include)
  target_compile_features(unitprof_runtime PRIVATE cxx_std_17)
  target_link_libraries(unitprof_runtime PRIVATE MPI::MPI_CXX)
  target_link_libraries(unitprof INTERFACE unitprof_runtime)
else()
  target_compile_definitions(unitprof INTERFACE UNITPROF_DISABLED)
endif()