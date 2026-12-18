# Fleet report server: collects the agents' reports (agent config "report") and answers updraftctl fleet status.
add_library(updraft_fleetserver STATIC FleetServer.cpp FleetServer.h MachineStore.cpp MachineStore.h CommandQueue.cpp CommandQueue.h)
target_include_directories(updraft_fleetserver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(updraft_fleetserver PUBLIC Updraft::core Updraft::httpserver Updraft::fleet Updraft::db Qt6::Core Qt6::Network)
add_executable(updraft-fleet-server main.cpp)
target_link_libraries(updraft-fleet-server PRIVATE updraft_fleetserver)
