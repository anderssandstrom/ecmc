cmake_minimum_required(VERSION 3.16)
project(ecmc_native_runtime LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(SUP "${ROOT}/devEcmcSup")
add_executable(ecmc-native main.cpp
  nativeLogging.cpp
  "${SUP}/motion/ecmcTrajectoryBase.cpp"
  "${SUP}/motion/ecmcTrajectoryTrapetz.cpp"
  "${SUP}/motion/ecmcAxisData.cpp"
  "${SUP}/main/ecmcError.cpp")
target_include_directories(ecmc-native PRIVATE
  "${SUP}/motion" "${SUP}/main" "${SUP}/com" "${SUP}/misc" "${SUP}/ethercat")
target_compile_definitions(ecmc-native PRIVATE ECMC_NATIVE_RUNTIME)
enable_testing()
add_test(NAME native_trajectory_smoke COMMAND ecmc-native)
