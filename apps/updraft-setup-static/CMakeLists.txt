# Self-contained installer stub: the updraft libraries are linked statically and there is no wizard (silent /S only).
# `updraftctl sfx` prefers it, so the resulting single file needs nothing but Qt Core beside it - and not even that
# when Qt itself was built static.
add_executable(updraft-setup-static ../updraft-setup/main.cpp)
target_compile_definitions(updraft-setup-static PRIVATE UPDRAFT_SETUP_CLI_ONLY)
target_link_libraries(updraft-setup-static PRIVATE Updraft::setup_static Qt6::Core)
install(TARGETS updraft-setup-static RUNTIME DESTINATION bin)
