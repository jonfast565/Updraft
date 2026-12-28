# What a build of Updraft Fleet asks of a computer, for its installers and for the agent (agent::ConsoleNeeds). A program runs where it was
# built for and on what is newer: on a Mac the deployment target, on Linux the C library of the computer it was built on. After project(), which says what is built for.
set(UPDRAFT_NEEDS_MACOS "${CMAKE_OSX_DEPLOYMENT_TARGET}")
if(APPLE AND NOT UPDRAFT_NEEDS_MACOS)   # then the compiler takes the system it runs on
  execute_process(COMMAND sw_vers -productVersion OUTPUT_VARIABLE _macos)
  string(REGEX MATCH "^[0-9]+\\.[0-9]+" UPDRAFT_NEEDS_MACOS "${_macos}")
endif()
set(UPDRAFT_NEEDS_GLIBC "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
  execute_process(COMMAND ldd --version OUTPUT_VARIABLE _ldd ERROR_QUIET)
  if(_ldd MATCHES "([0-9]+\\.[0-9]+)")
    set(UPDRAFT_NEEDS_GLIBC "${CMAKE_MATCH_1}")
  endif()
endif()
# Said here and not found out by a person: an installer without it would let Updraft Fleet in anywhere.
if((APPLE AND NOT UPDRAFT_NEEDS_MACOS) OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING AND NOT UPDRAFT_NEEDS_GLIBC))
  message(FATAL_ERROR "It can't be told which systems this build runs on (cmake/UpdraftNeeds.cmake)")
endif()
