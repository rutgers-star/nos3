# build.sh exports MK3_PROFILE to this per-architecture build. The application
# profiles install their specific startup script in place of the default.
if("$ENV{MK3_PROFILE}" MATCHES "^(link|watchdog)$")
  install(FILES ${MISSION_DEFS}/$ENV{MK3_PROFILE}_cfe_es_startup.scr
          DESTINATION ${TGTNAME}/${INSTALL_SUBDIR} RENAME cfe_es_startup.scr)
endif()
