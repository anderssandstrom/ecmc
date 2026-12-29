cmake_minimum_required(VERSION 3.16)
project(ecmc_native_core LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
get_filename_component(SUP "${CMAKE_CURRENT_SOURCE_DIR}/../../../devEcmcSup" ABSOLUTE)
set(core_dirs main ethercat com motion plc plugin logic misc sequence)
set(core_sources)
set(core_includes)
foreach(dir IN LISTS core_dirs)
  file(GLOB sources CONFIGURE_DEPENDS "${SUP}/${dir}/*.cpp" "${SUP}/${dir}/*.c")
  list(APPEND core_sources ${sources})
  list(APPEND core_includes "${SUP}/${dir}")
endforeach()
# Only clearly EPICS-specific adapters are excluded initially.
# Mixed runtime files stay in the target until their dependencies are separated.
list(FILTER core_sources EXCLUDE REGEX "/(ecmcMain|ecmcAsynPortDriverUtils|ecmcAsynLink|ecmcAsynDataItem|ecmcAsynPortDriver)\\.cpp$")
set(ECMC_ETHERLAB_ROOT "/opt/etherlab" CACHE PATH "EtherLab installation")
set(ECMC_RUCKIG_ROOT "" CACHE PATH "Ruckig source or installation")
set(ECMC_EXPRTK_ROOT "" CACHE PATH "ExprTk header directory")
# Build the same expression engine implementation as the EPICS module.
# Do not link the EPICS exprtkSupport library into a native build.
set(exprtk_sources
  "${ECMC_EXPRTK_ROOT}/exprtkIF.cpp"
  "${ECMC_EXPRTK_ROOT}/exprtkImp.cpp"
  "${ECMC_EXPRTK_ROOT}/exprtkWrap.cpp")
add_library(ecmc-native-exprtk STATIC ${exprtk_sources})
target_include_directories(ecmc-native-exprtk PRIVATE "${ECMC_EXPRTK_ROOT}")

# The EPICS makefile generates this symbol; provide the same version
# information when using CMake, without modifying the source checkout.
get_filename_component(repo "${SUP}/.." ABSOLUTE)
set(version_source "${CMAKE_CURRENT_BINARY_DIR}/gitversion.c")
execute_process(
  COMMAND sh "${repo}/tools/gitversion.sh" "${version_source}"
  WORKING_DIRECTORY "${repo}"
  RESULT_VARIABLE version_result)
if(NOT version_result EQUAL 0)
  message(FATAL_ERROR "Could not generate ECMC git version")
endif()
list(FILTER core_sources EXCLUDE REGEX "/gitversion\\.c$")
add_library(ecmc-native-core SHARED ${core_sources} "${version_source}")
target_compile_definitions(ecmc-native-core PUBLIC ECMC_NATIVE_RUNTIME)
target_include_directories(ecmc-native-core PUBLIC "${SUP}" ${core_includes}
  "${ECMC_ETHERLAB_ROOT}/include"
  "${ECMC_RUCKIG_ROOT}/include" "${ECMC_RUCKIG_ROOT}/include/ruckig"
  "${ECMC_EXPRTK_ROOT}")
find_package(Threads REQUIRED)
target_link_directories(ecmc-native-core PRIVATE "${ECMC_ETHERLAB_ROOT}/lib" "${ECMC_RUCKIG_ROOT}/build")
target_link_libraries(ecmc-native-core PRIVATE ecmc-native-exprtk Threads::Threads ${CMAKE_DL_LIBS} ethercat ruckig)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(ecmc-native-core PRIVATE -Wl,--no-undefined)
endif()
list(LENGTH core_sources count)
message(STATUS "Native core: ${count} existing production translation units")

add_executable(ecmc-native-runner scriptRunner.cpp)
set_target_properties(ecmc-native-runner PROPERTIES OUTPUT_NAME ecmc-native)
find_package(yaml-cpp REQUIRED)
target_link_libraries(ecmc-native-runner PRIVATE ecmc-native-core yaml-cpp)

include(CTest)
option(ECMC_ENABLE_OPCUA "Build optional OPC UA scalar adapter" OFF)
if(ECMC_ENABLE_OPCUA)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../opcua" "${CMAKE_CURRENT_BINARY_DIR}/opcua")
  target_link_libraries(ecmc-native-runner PRIVATE ecmc-native-opcua)
  target_compile_definitions(ecmc-native-runner PRIVATE ECMC_ENABLE_OPCUA)
endif()

if(BUILD_TESTING)
  add_executable(native-bus-topology-smoke nativeBusTopologySmoke.cpp)
  add_test(NAME native_bus_topology COMMAND native-bus-topology-smoke)
  add_test(NAME native_yaml_startup COMMAND ecmc-native-runner "${CMAKE_CURRENT_SOURCE_DIR}/examples/virtual.yaml" --check)
  set_tests_properties(native_yaml_startup PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE)
  add_test(NAME native_yaml_lifecycle COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/testYamlLifecycle.sh" $<TARGET_FILE:ecmc-native-runner> "${CMAKE_CURRENT_SOURCE_DIR}/examples/virtual.yaml")
  set_tests_properties(native_yaml_lifecycle PROPERTIES TIMEOUT 40 RUN_SERIAL TRUE)
  add_test(NAME native_yaml_validation COMMAND ${CMAKE_COMMAND} -DRUNNER=$<TARGET_FILE:ecmc-native-runner> -P "${CMAKE_CURRENT_SOURCE_DIR}/testYamlValidation.cmake")
  set_tests_properties(native_yaml_validation PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
  add_executable(native-config-interpreter configInterpreterSmoke.cpp)
  target_link_libraries(native-config-interpreter PRIVATE ecmc-native-core)
  add_test(NAME native_config_interpreter COMMAND native-config-interpreter)
  add_executable(native-config-macros configMacrosSmoke.cpp)
  target_link_libraries(native-config-macros PRIVATE ecmc-native-core)
  add_test(NAME native_config_macros COMMAND native-config-macros)
  set_tests_properties(native_config_macros PROPERTIES TIMEOUT 10)
  add_executable(native-config-expression configExpressionSmoke.cpp)
  target_link_libraries(native-config-expression PRIVATE ecmc-native-core)
  add_test(NAME native_config_expression COMMAND native-config-expression)
  set_tests_properties(native_config_expression PROPERTIES TIMEOUT 10)
  add_test(NAME native_script_runner COMMAND ecmc-native-runner "${CMAKE_CURRENT_SOURCE_DIR}/examples/plc.ecmc")
  set_tests_properties(native_script_runner PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/.." "${CMAKE_CURRENT_BINARY_DIR}/native-unit")
  add_executable(native-core-smoke coreSmoke.cpp)
  target_compile_definitions(native-core-smoke PRIVATE ECMC_NATIVE_RUNTIME)
  target_include_directories(native-core-smoke PRIVATE "${SUP}" ${core_includes}
    "${ECMC_ETHERLAB_ROOT}/include" "${ECMC_RUCKIG_ROOT}/include"
    "${ECMC_RUCKIG_ROOT}/include/ruckig" "${ECMC_EXPRTK_ROOT}")
  target_link_libraries(native-core-smoke PRIVATE ecmc-native-core)
  add_test(NAME native_production_core COMMAND native-core-smoke)
  set_tests_properties(native_production_core PROPERTIES TIMEOUT 30)
  add_executable(native-runtime-smoke runtimeSmoke.cpp)
  target_compile_definitions(native-runtime-smoke PRIVATE ECMC_NATIVE_RUNTIME)
  target_include_directories(native-runtime-smoke PRIVATE "${SUP}/com" "${SUP}/main" "${SUP}/plc")
  target_link_libraries(native-runtime-smoke PRIVATE ecmc-native-core Threads::Threads)
  add_test(NAME native_production_rt_loop COMMAND native-runtime-smoke)
  set_tests_properties(native_production_rt_loop PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE)
endif()
