cmake_minimum_required(VERSION 2.6.4)
project(CFS_DCE_APP C)

include(../../../ComponentSettings.cmake)

include_directories(mission_inc)
include_directories(platform_inc)
include_directories(src)
include_directories(../shared)
include_directories(${hwlib_MISSION_DIR}/fsw/public_inc)
include_directories(${APPLICATION_PLATFORM_INC_LIST})

aux_source_directory(src APP_SRC_FILES)

# The BCT DCE protocol (framing, addresses, scaling) is proprietary and
# export-controlled, so it lives in the private dce-protocol submodule.
# Without it the app builds against a stand-in that refuses every request,
# and DCE ENABLE reports that the protocol layer is absent.
set(DCE_PROTOCOL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../dce-protocol")
if (EXISTS "${DCE_PROTOCOL_DIR}/CMakeLists.txt")
  message(STATUS "DCE: building with the dce-protocol layer")
  set(DCE_PROTO_PUBLIC_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../shared" CACHE PATH "Public dce_proto.h directory")
  add_subdirectory("${DCE_PROTOCOL_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/dce-protocol")
  add_cfe_app(dce ${APP_SRC_FILES})
  target_link_libraries(dce dce_protocol)
  set(DCE_HAVE_PROTOCOL TRUE)
else ()
  message(STATUS "DCE: dce-protocol submodule absent; building the stand-in (ENABLE will refuse)")
  add_cfe_app(dce ${APP_SRC_FILES} ../shared/dce_proto_unavailable.c)
  set(DCE_HAVE_PROTOCOL FALSE)
endif ()

# add_cfe_tables finds the CPUs for an app by its bare name ("dce"), but a
# component is registered under its path ("dce/fsw/cfs"), so that lookup is
# empty and no table would be built. Name each CPU explicitly instead.
foreach(TGTNAME ${APP_DYNAMIC_TARGET_LIST} ${APP_STATIC_TARGET_LIST})
  add_cfe_tables(dce tables/dce_config_tbl.c)
endforeach()
unset(TGTNAME)

if (ENABLE_UNIT_TESTS)
  add_subdirectory(unit-test)
endif (ENABLE_UNIT_TESTS)
