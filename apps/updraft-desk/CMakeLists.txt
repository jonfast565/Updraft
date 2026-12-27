# The agent's helper for a screen nobody sits at (desktop.unattended): the agent starts it for one session, and it ends with it. Standard
# C++20, no Qt. On a Mac the Updraft app does this itself (`updraft --unattended`): the system allows seeing the screen to one program.
add_executable(updraft-desk main.cpp)
updraft_program_version(updraft-desk "Updraft screen helper")
target_link_libraries(updraft-desk PRIVATE Updraft::desk_helper)
install(TARGETS updraft-desk RUNTIME DESTINATION bin COMPONENT agent)
