# Self-update helper: linked statically against the Updraft libraries so it keeps working while the agent's own
# libraries are being replaced. Standard C++ only: it links no Qt (tests/no_qt_links.cmake checks it).
add_executable(updraft-swap SwapMain.cpp SwapMain.h main.cpp)
updraft_program_version(updraft-swap "Updraft update helper")
target_link_libraries(updraft-swap PRIVATE Updraft::swap_static)
updraft_static_runtime(updraft-swap)
install(TARGETS updraft-swap RUNTIME DESTINATION bin COMPONENT agent)
