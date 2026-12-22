include(${CMAKE_SOURCE_DIR}/cmake/host-warnings.cmake)

# Unity itself is third-party code: build it without our strict warning set.
add_library(unity STATIC ${CMAKE_SOURCE_DIR}/external/unity/src/unity.c)
target_include_directories(unity PUBLIC ${CMAKE_SOURCE_DIR}/external/unity/src)

# add_unity_test(<name> SOURCES <files...>)
# Builds one test executable from tests/<name>.c plus the given production sources
# and registers it with CTest.
function(add_unity_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})
    add_executable(${name} ${CMAKE_CURRENT_SOURCE_DIR}/${name}.c ${ARG_SOURCES})
    target_include_directories(${name} PRIVATE ${PORTABLE_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR}/fakes)
    target_compile_options(${name} PRIVATE ${HOST_WARNING_FLAGS})
    target_link_libraries(${name} PRIVATE unity)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

add_unity_test(test_crc32 SOURCES ${CMAKE_SOURCE_DIR}/diag/src/crc32.c)
add_unity_test(test_can_dlc SOURCES ${CMAKE_SOURCE_DIR}/can_stack/src/can_dlc.c)
add_unity_test(test_can_timing SOURCES ${CMAKE_SOURCE_DIR}/can_stack/src/can_timing.c)
add_unity_test(test_can_router SOURCES ${CMAKE_SOURCE_DIR}/can_stack/src/can_router.c)
add_unity_test(test_can_sched SOURCES ${CMAKE_SOURCE_DIR}/can_stack/src/can_sched.c)
add_unity_test(test_app_signals SOURCES ${CMAKE_SOURCE_DIR}/app/src/app_signals.c)
add_unity_test(test_hb_monitor SOURCES ${CMAKE_SOURCE_DIR}/app/src/hb_monitor.c)
add_unity_test(test_fsm SOURCES ${CMAKE_SOURCE_DIR}/app/src/fsm.c)
add_unity_test(test_busoff_mgr SOURCES ${CMAKE_SOURCE_DIR}/can_stack/src/busoff_mgr.c)
add_unity_test(test_dtc SOURCES ${CMAKE_SOURCE_DIR}/diag/src/dtc.c)
add_unity_test(test_nvm_store SOURCES
    ${CMAKE_SOURCE_DIR}/diag/src/nvm_store.c
    ${CMAKE_SOURCE_DIR}/diag/src/crc32.c
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes/fake_flash.c)
add_unity_test(test_isotp_rx SOURCES ${CMAKE_SOURCE_DIR}/can_stack/src/isotp.c ${CMAKE_SOURCE_DIR}/can_stack/src/can_dlc.c)
add_unity_test(test_isotp_tx SOURCES ${CMAKE_SOURCE_DIR}/can_stack/src/isotp.c ${CMAKE_SOURCE_DIR}/can_stack/src/can_dlc.c)
set(UDS_SOURCES
    ${CMAKE_SOURCE_DIR}/diag/src/uds_server.c
    ${CMAKE_SOURCE_DIR}/diag/src/dtc.c)
add_unity_test(test_uds_core SOURCES ${UDS_SOURCES})
add_unity_test(test_uds_22_11 SOURCES ${UDS_SOURCES} ${CMAKE_SOURCE_DIR}/diag/src/uds_dids.c)
add_unity_test(test_uds_19_14 SOURCES ${UDS_SOURCES})
add_unity_test(test_wdg_supervisor SOURCES ${CMAKE_SOURCE_DIR}/app/src/wdg_supervisor.c)
add_unity_test(test_rt_stats SOURCES ${CMAKE_SOURCE_DIR}/app/src/rt_stats.c)
add_unity_test(test_app_ctrl SOURCES
    ${CMAKE_SOURCE_DIR}/app/src/app_ctrl.c
    ${CMAKE_SOURCE_DIR}/app/src/hb_monitor.c
    ${CMAKE_SOURCE_DIR}/app/src/fsm.c
    ${CMAKE_SOURCE_DIR}/can_stack/src/busoff_mgr.c
    ${CMAKE_SOURCE_DIR}/diag/src/dtc.c)
add_unity_test(test_diag_store SOURCES
    ${CMAKE_SOURCE_DIR}/diag/src/diag_store.c
    ${CMAKE_SOURCE_DIR}/diag/src/nvm_store.c
    ${CMAKE_SOURCE_DIR}/diag/src/crc32.c
    ${CMAKE_SOURCE_DIR}/diag/src/dtc.c
    ${CMAKE_SOURCE_DIR}/tests/fakes/fake_flash.c)
add_unity_test(test_diag_link SOURCES
    ${CMAKE_SOURCE_DIR}/diag/src/diag_link.c
    ${CMAKE_SOURCE_DIR}/can_stack/src/isotp.c
    ${CMAKE_SOURCE_DIR}/can_stack/src/can_dlc.c
    ${UDS_SOURCES})
add_unity_test(test_app_can SOURCES
    ${CMAKE_SOURCE_DIR}/app/src/app_can.c
    ${CMAKE_SOURCE_DIR}/app/src/app_ctrl.c
    ${CMAKE_SOURCE_DIR}/app/src/app_signals.c
    ${CMAKE_SOURCE_DIR}/app/src/hb_monitor.c
    ${CMAKE_SOURCE_DIR}/app/src/fsm.c
    ${CMAKE_SOURCE_DIR}/can_stack/src/busoff_mgr.c
    ${CMAKE_SOURCE_DIR}/can_stack/src/can_router.c
    ${CMAKE_SOURCE_DIR}/can_stack/src/can_sched.c
    ${CMAKE_SOURCE_DIR}/can_stack/src/isotp.c
    ${CMAKE_SOURCE_DIR}/can_stack/src/can_dlc.c
    ${CMAKE_SOURCE_DIR}/diag/src/diag_link.c
    ${UDS_SOURCES})
add_unity_test(test_peer_sim SOURCES ${CMAKE_SOURCE_DIR}/app/src/peer_sim.c)
add_unity_test(test_bus_monitor SOURCES ${CMAKE_SOURCE_DIR}/app/src/bus_monitor.c)
