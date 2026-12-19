# Fleet report server: collects the agents' reports (agent config "report") and answers updraftctl fleet status.
# Standard C++20 only: the executable links no Qt (tests/no_qt_links.cmake checks it).
add_library(updraft_fleetserver STATIC FleetServer.cpp FleetServer.h MachineStore.cpp MachineStore.h CommandQueue.cpp CommandQueue.h ReportStore.cpp ReportStore.h FleetFields.cpp FleetFields.h FleetSummary.cpp FleetSummary.h)
target_include_directories(updraft_fleetserver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(updraft_fleetserver PUBLIC Updraft::base Updraft::httpserver Updraft::fleet Updraft::db)
add_executable(updraft-fleet-server main.cpp)
target_link_libraries(updraft-fleet-server PRIVATE updraft_fleetserver Updraft::io)
if(TARGET Updraft::db_postgres)
  target_link_libraries(updraft-fleet-server PRIVATE Updraft::db_postgres)
  target_compile_definitions(updraft-fleet-server PRIVATE UPDRAFT_HAVE_POSTGRES)
endif()
