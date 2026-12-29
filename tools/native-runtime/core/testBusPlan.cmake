set(system "${CMAKE_CURRENT_BINARY_DIR}/bus-plan-system.yaml")
set(catalog "${CMAKE_CURRENT_BINARY_DIR}/bus-plan-catalog.yaml")
file(WRITE "${system}" "version: 1\naxes: []\nethercat: {masters: [{id: 0, slaves: [{id: 0, name: coupler, type: EK1100}]}]}\n")
file(WRITE "${catalog}" "version: 1\nprofiles: {EK1100: {vendor: 2, product: 0x044c2c52, portWiringCheck: true, entries: []}}\n")
execute_process(COMMAND "${RUNNER}" "${system}" --plan-bus "${catalog}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
if(NOT status STREQUAL "0" OR NOT output MATCHES "Cfg\\.EcApplyConfig\\(1\\)")
  message(FATAL_ERROR "Bus plan failed: ${status} ${output} ${error}")
endif()
file(WRITE "${catalog}" "version: 1\nprofiles: {}\n")
execute_process(COMMAND "${RUNNER}" "${system}" --plan-bus "${catalog}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
if(NOT status STREQUAL "1" OR NOT error MATCHES "Unknown hardware profile" OR NOT output STREQUAL "")
  message(FATAL_ERROR "Invalid catalog was not rejected: ${status} ${output} ${error}")
endif()

# Signal preflight must never request hardware for invalid declarations.
file(WRITE "${catalog}" [=[
version: 1
profiles:
  EL2008:
    vendor: 2
    product: 0x07d83052
    direction: output
    syncManager: 0
    entries: [{name: binaryOutput01, alias: BO01, pdo: 0x1600, index: 0x7000, subindex: 1, type: B1}]
]=])
set(base "version: 1\naxes: []\nethercat: {masters: [{id: 0, slaves: [{name: outputs, type: EL2008}]}]}\n")
file(WRITE "${system}" "${base}signals: [{name: enable, device: outputs, entry: BO01, direction: output, type: B1}]\n")
execute_process(COMMAND "${RUNNER}" "${system}" --plan-bus "${catalog}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
if(NOT status STREQUAL "0" OR NOT output MATCHES "binaryOutput01")
  message(FATAL_ERROR "Valid signal plan failed: ${status} ${output} ${error}")
endif()
function(reject_signal declaration diagnostic)
  file(WRITE "${system}" "${base}signals: ${declaration}\n")
  foreach(mode --plan-bus --configure-bus)
    execute_process(COMMAND "${RUNNER}" "${system}" "${mode}" "${catalog}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
    if(NOT status STREQUAL "1" OR NOT error MATCHES "${diagnostic}" OR NOT output STREQUAL "")
      message(FATAL_ERROR "Signal preflight failed: ${mode} ${status} ${output} ${error}")
    endif()
  endforeach()
endfunction()
reject_signal("[{name: enable, device: missing, entry: BO01, direction: output, type: B1}]" "Unknown PDO")
reject_signal("[{name: enable, device: outputs, entry: missing, direction: output, type: B1}]" "Unknown PDO")
reject_signal("[{name: enable, device: outputs, entry: BO01, direction: input, type: B1}]" "direction or type mismatch")
reject_signal("[{name: enable, device: outputs, entry: BO01, direction: output, type: U16}]" "Unsupported signal direction or type")
reject_signal("[{name: enable, device: outputs, entry: BO01, direction: output, type: B1}, {name: enable, device: outputs, entry: BO01, direction: output, type: B1}]" "Invalid or duplicate signal")

file(REMOVE "${system}" "${catalog}")

set(directory "${CMAKE_CURRENT_BINARY_DIR}/bus-plan-individual")
file(MAKE_DIRECTORY "${directory}")
file(WRITE "${directory}/EK1100.yaml" "version: 1\ntype: EK1100\nvendor: 0x2\nproduct: 0x044c2c52\nportWiringCheck: true\nsyncManagers: []\n")
file(WRITE "${system}" "version: 1\naxes: []\nethercat: {masters: [{id: 0, slaves: [{name: coupler, type: EK1100}]}]}\n")
execute_process(COMMAND "${RUNNER}" "${system}" --plan-bus "${directory}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
if(NOT status STREQUAL "0" OR NOT output MATCHES "EcSetSlavePortWiringCheckEnable")
  message(FATAL_ERROR "Directory plan failed: ${status} ${output} ${error}")
endif()
file(COPY "${directory}/EK1100.yaml" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
file(RENAME "${CMAKE_CURRENT_BINARY_DIR}/EK1100.yaml" "${directory}/duplicate.yml")
execute_process(COMMAND "${RUNNER}" "${system}" --plan-bus "${directory}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
if(NOT status STREQUAL "1" OR NOT error MATCHES "Duplicate hardware profile" OR NOT output STREQUAL "")
  message(FATAL_ERROR "Duplicate profile not rejected: ${status} ${output} ${error}")
endif()
file(REMOVE "${system}" "${directory}/EK1100.yaml" "${directory}/duplicate.yml")
file(REMOVE_RECURSE "${directory}")
