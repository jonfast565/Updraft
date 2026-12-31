# Test: every library of ours that BIN loads, by itself or through another one, is among PACKED (updraft_own_libraries).
cmake_minimum_required(VERSION 3.21)   # a script has no project to say it
file(GET_RUNTIME_DEPENDENCIES EXECUTABLES ${BIN} RESOLVED_DEPENDENCIES_VAR found UNRESOLVED_DEPENDENCIES_VAR lost
     PRE_INCLUDE_REGEXES "libupdraft_" PRE_EXCLUDE_REGEXES ".*")
if(lost)
  message(FATAL_ERROR "${BIN} loads what isn't built: ${lost}")
endif()
if(PACKED AND NOT found)
  message(FATAL_ERROR "found no library of ours in ${BIN}, and expected ${PACKED}")
endif()
foreach(library IN LISTS found)
  get_filename_component(name "${library}" NAME)
  if(NOT name IN_LIST PACKED)
    message(SEND_ERROR "${name} would be missing in the package of ${BIN}")
  endif()
endforeach()
