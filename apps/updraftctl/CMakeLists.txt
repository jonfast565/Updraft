add_executable(updraftctl main.cpp)
updraft_program_version(updraftctl "Updraft command line")
target_link_libraries(updraftctl PRIVATE updraft_ctl)
install(TARGETS updraftctl RUNTIME DESTINATION bin COMPONENT agent)
install(TARGETS updraftctl RUNTIME DESTINATION bin COMPONENT console)   # signing and pushing commands
updraft_codesign(updraftctl)
