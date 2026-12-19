add_executable(updraftd main.cpp)
# Standard C++20 only: the agent links no Qt (tests/no_qt_links.cmake checks it).
target_link_libraries(updraftd PRIVATE Updraft::agent Updraft::io_curl)
if(UPDRAFT_WINDOWS_SUPPORT AND WIN32)
  target_sources(updraftd PRIVATE ServiceWin.cpp ServiceWin.h)
  target_compile_definitions(updraftd PRIVATE UPDRAFT_WINDOWS_SUPPORT)
  target_link_libraries(updraftd PRIVATE advapi32)
endif()
install(TARGETS updraftd RUNTIME DESTINATION bin)
