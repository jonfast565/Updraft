# Self-update helper: linked statically against the Updraft libraries so it keeps working while the agent's own
# libraries are being replaced (Qt Core stays dynamic unless the Qt kit is static).
add_executable(updraft-swap main.cpp)
target_link_libraries(updraft-swap PRIVATE Updraft::swap_static Qt6::Core)
install(TARGETS updraft-swap RUNTIME DESTINATION bin)
