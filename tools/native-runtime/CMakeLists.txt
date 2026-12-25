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
add_executable(native-data-item-smoke dataItemSmoke.cpp
  "${SUP}/com/ecmcDataItem.cpp"
  "${SUP}/com/ecmcAsynPortDriverUtils.cpp")
target_include_directories(native-data-item-smoke PRIVATE "${SUP}/com" "${SUP}/main")
target_compile_definitions(native-data-item-smoke PRIVATE ECMC_NATIVE_RUNTIME)
add_test(NAME native_data_item_smoke COMMAND native-data-item-smoke)

find_package(Threads REQUIRED)
target_link_libraries(native-data-item-smoke PRIVATE Threads::Threads)
add_executable(native-platform-smoke platformSmoke.cpp)
target_include_directories(native-platform-smoke PRIVATE "${SUP}/com")
target_compile_definitions(native-platform-smoke PRIVATE ECMC_NATIVE_RUNTIME)
target_link_libraries(native-platform-smoke PRIVATE Threads::Threads)
add_test(NAME native_platform_smoke COMMAND native-platform-smoke)
set_tests_properties(native_platform_smoke PROPERTIES TIMEOUT 10)
