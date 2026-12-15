##################################################################
#
# DCE app unit tests
#
#  WHEELS  wheel command logic (dce_wheels.c), no stubs
#  ALL     app and link task (dce_app.c, dce_link.c) against stubbed
#          cFE, OSAL, UART and protocol layer
#
##################################################################

include_directories(${PROJECT_SOURCE_DIR}/src)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/inc)
include_directories(${hwlib_MISSION_DIR}/fsw/public_inc)
include_directories(${PROJECT_SOURCE_DIR}/../../../../fsw/osal/ut_assert/inc)

add_cfe_coverage_test(dce WHEELS
    "coveragetest/coveragetest_dce_wheels.c"
    "../src/dce_wheels.c"
)
target_link_libraries(coverage-dce-WHEELS-testrunner m)

add_cfe_coverage_stubs(dce-internal stubs/libuart_stubs.c stubs/dce_proto_stubs.c)
target_link_libraries(coverage-dce-internal-stubs ut_core_api_stubs ut_assert)
target_include_directories(coverage-dce-internal-stubs PUBLIC $<TARGET_PROPERTY:dce,INCLUDE_DIRECTORIES>)

add_cfe_coverage_test(dce ALL
    "coveragetest/coveragetest_dce_app.c"
    "../src/dce_app.c"
    "../src/dce_link.c"
    "../src/dce_wheels.c"
)
add_cfe_coverage_dependency(dce ALL dce-internal)
