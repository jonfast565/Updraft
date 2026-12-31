# Fleet report server: collects the agents' reports (agent config "report") and answers updraftctl fleet status.
# Standard C++20 only: the executable links no Qt (tests/no_qt_links.cmake checks it).
add_executable(updraft-fleet-server FleetServerMain.cpp main.cpp)
updraft_program_version(updraft-fleet-server "Updraft fleet server")
set_target_properties(updraft-fleet-server PROPERTIES OUTPUT_NAME updraftfleetd)   # what it is called when installed
target_link_libraries(updraft-fleet-server PRIVATE updraft_fleet_server Updraft::io)
if(TARGET Updraft::db_postgres)
  target_link_libraries(updraft-fleet-server PRIVATE Updraft::db_postgres)
  target_compile_definitions(updraft-fleet-server PRIVATE UPDRAFT_HAVE_POSTGRES)
endif()
install(TARGETS updraft-fleet-server RUNTIME DESTINATION bin COMPONENT server)   # the server installers only
