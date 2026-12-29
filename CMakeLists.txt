cmake_minimum_required(VERSION 3.16)
project(UnitProfiler VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(MPI REQUIRED COMPONENTS CXX)

add_library(unitprof_runtime STATIC src/profiler.cpp src/config.cpp)
set_target_properties(unitprof_runtime PROPERTIES EXPORT_NAME UnitProfiler POSITION_INDEPENDENT_CODE ON)
add_library(UnitProfiler::UnitProfiler ALIAS unitprof_runtime)
target_link_libraries(unitprof_runtime PRIVATE MPI::MPI_CXX)

add_library(unitprof_disabled INTERFACE)
set_target_properties(unitprof_disabled PROPERTIES EXPORT_NAME Disabled)
add_library(UnitProfiler::Disabled ALIAS unitprof_disabled)
target_compile_definitions(unitprof_disabled INTERFACE UNITPROF_DISABLED)

add_library(unitprof_recorder STATIC
  src/event.cpp
  src/worker.cpp
  src/trace.cpp
  src/recorder.cpp)
set_target_properties(unitprof_recorder PROPERTIES EXPORT_NAME Recorder POSITION_INDEPENDENT_CODE ON)
add_library(UnitProfiler::Recorder ALIAS unitprof_recorder)
target_link_libraries(unitprof_recorder PUBLIC MPI::MPI_CXX PRIVATE unitprof_runtime)

foreach(target unitprof_runtime unitprof_disabled unitprof_recorder)
  target_include_directories(${target} INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
  target_compile_features(${target} INTERFACE cxx_std_17)
endforeach()
target_include_directories(unitprof_runtime PRIVATE include)
target_compile_features(unitprof_runtime PRIVATE cxx_std_17)

option(UNITPROF_ENABLE "Enable MPI profiling for the local unitprof target" ON)
add_library(unitprof INTERFACE)
if(UNITPROF_ENABLE)
  target_link_libraries(unitprof INTERFACE unitprof_runtime)
else()
  target_link_libraries(unitprof INTERFACE unitprof_disabled)
endif()

add_executable(unitprof-recorder src/main.cpp)
set_target_properties(unitprof-recorder PROPERTIES EXPORT_NAME RecorderWithMain)
add_executable(UnitProfiler::RecorderWithMain ALIAS unitprof-recorder)
target_link_libraries(unitprof-recorder PRIVATE UnitProfiler::Recorder)

set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/UnitProfiler")
install(TARGETS unitprof_runtime unitprof_disabled unitprof_recorder unitprof-recorder EXPORT UnitProfilerTargets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT UnitProfilerTargets NAMESPACE UnitProfiler:: DESTINATION "${package_dir}")
export(EXPORT UnitProfilerTargets NAMESPACE UnitProfiler:: FILE UnitProfilerTargets.cmake)
configure_package_config_file(cmake/UnitProfilerConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/UnitProfilerConfig.cmake" INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file(UnitProfilerConfigVersion.cmake COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/UnitProfilerConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/UnitProfilerConfigVersion.cmake" DESTINATION "${package_dir}")

option(UNITPROF_BUILD_TESTS "Build MPI examples and tests" OFF)
if(UNITPROF_BUILD_TESTS)
  enable_testing()
  configure_file(.unitprof .unitprof COPYONLY)
  add_executable(example example.cpp)
  target_link_libraries(example PRIVATE unitprof)
  if(UNITPROF_ENABLE)
    add_executable(external tests/external.cpp)
    target_link_libraries(external PRIVATE unitprof MPI::MPI_CXX)
    add_test(NAME automatic COMMAND ${MPIEXEC_EXECUTABLE} -n 2 $<TARGET_FILE:example> : -n 1 $<TARGET_FILE:UnitProfiler::RecorderWithMain>)
    add_test(NAME trace COMMAND ${CMAKE_COMMAND} -DTRACE=trace.log -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check.cmake)
    add_test(NAME external COMMAND ${MPIEXEC_EXECUTABLE} -n 1 $<TARGET_FILE:UnitProfiler::RecorderWithMain> : -n 1 $<TARGET_FILE:external>)
    set_tests_properties(trace PROPERTIES DEPENDS automatic)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/rank0")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/rank0/.unitprof" "parent 0\nbuffer_lines 3\n")
    set_tests_properties(external PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/rank0")
    add_test(NAME memory_trace COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/memory.cmake)
    set_tests_properties(memory_trace PROPERTIES DEPENDS external)
    set_tests_properties(automatic external PROPERTIES TIMEOUT 30)
  else()
    add_test(NAME disabled COMMAND example)
  endif()
endif()
