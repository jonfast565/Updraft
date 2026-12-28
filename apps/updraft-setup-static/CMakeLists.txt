# Self-contained installer stub: the updraft libraries are linked statically and there is no wizard (silent /S only).
# `updraftctl sfx` prefers it, so the resulting single file needs no Qt at all.
add_executable(updraft-setup-static ../updraft-setup/CarriedWizard.cpp ../updraft-setup/NoWizardNotice.cpp ../updraft-setup/PrintHost.cpp ../updraft-setup/SetupMain.cpp ../updraft-setup/main.cpp)
updraft_program_version(updraft-setup-static "Updraft Setup")
target_compile_definitions(updraft-setup-static PRIVATE UPDRAFT_SETUP_CLI_ONLY)
target_link_libraries(updraft-setup-static PRIVATE Updraft::setup_static)
updraft_static_runtime(updraft-setup-static)
install(TARGETS updraft-setup-static RUNTIME DESTINATION bin)
if(WIN32)
  target_link_libraries(updraft-setup-static PRIVATE user32)   # the message box a double-click gets
endif()
