# Self-contained installer stub: the updraft libraries are linked statically and there is no wizard (silent /S only).
# `updraftctl sfx` prefers it, so the resulting single file needs no Qt at all.
add_executable(updraft-setup-static ../updraft-setup/CarriedWizard.cpp ../updraft-setup/NoWizardNotice.cpp ../updraft-setup/PrintHost.cpp ../updraft-setup/SetupMain.cpp ../updraft-setup/main.cpp)
updraft_program_version(updraft-setup-static "Updraft Setup")
target_compile_definitions(updraft-setup-static PRIVATE UPDRAFT_SETUP_CLI_ONLY)
target_link_libraries(updraft-setup-static PRIVATE Updraft::setup_static)
updraft_static_runtime(updraft-setup-static)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")   # it starts on a computer that has nothing but the C library (tests/standalone_links_linux.cmake)
  target_sources(updraft-setup-static PRIVATE LateCurl.cpp LateCurl.h)
  target_link_options(updraft-setup-static PRIVATE -static-libstdc++ -static-libgcc)
  set_target_properties(updraft-setup-static PROPERTIES RULE_LAUNCH_LINK
    "${CMAKE_COMMAND} -P ${PROJECT_SOURCE_DIR}/cmake/LinkCarried.cmake -- ")
endif()
install(TARGETS updraft-setup-static RUNTIME DESTINATION bin)
if(WIN32)
  target_link_libraries(updraft-setup-static PRIVATE user32)   # the message box a double-click gets
endif()
