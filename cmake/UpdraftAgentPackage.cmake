# The agent as a package of its own, by which agents update themselves (docs/self-update.md):
#   cmake --build BUILD --target updraft_agent_package   -> BUILD/updraft-<version>-<platform>.upkg
# On Windows it holds the same as UpdraftSetup, so that an uninstall still finds everything (UpdraftWindowsInstaller.cmake).
# The project's own shared libraries behind a target, through all of its links.
function(updraft_own_libraries target out)
  set(found ${${out}})
  get_target_property(links ${target} LINK_LIBRARIES)
  foreach(link IN LISTS links)
    if(NOT TARGET "${link}")
      continue()
    endif()
    get_target_property(real ${link} ALIASED_TARGET)
    if(real)
      set(link ${real})
    endif()
    get_target_property(type ${link} TYPE)
    if(link MATCHES "^updraft_" AND type STREQUAL "SHARED_LIBRARY" AND NOT link IN_LIST found)
      list(APPEND found ${link})
      updraft_own_libraries(${link} found)
    endif()
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

set(UPDRAFT_AGENT_PROGRAMS updraftd updraftctl updraft-swap)
if(TARGET updraft-desk AND NOT APPLE)   # on a Mac the app does this
  list(APPEND UPDRAFT_AGENT_PROGRAMS updraft-desk)
endif()
if(TARGET updraft-boot-helper)   # does nothing until its setup is run (docs/netboot.md)
  list(APPEND UPDRAFT_AGENT_PROGRAMS updraft-boot-helper)
endif()
set(UPDRAFT_AGENT_LIBRARIES "")
foreach(program IN LISTS UPDRAFT_AGENT_PROGRAMS)
  updraft_own_libraries(${program} UPDRAFT_AGENT_LIBRARIES)
endforeach()

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
  set(_platform arm64)
else()
  set(_platform x64)
endif()
if(APPLE)
  set(_platform macos-${_platform})
else()
  string(TOLOWER "${CMAKE_SYSTEM_NAME}" _system)
  set(_platform ${_system}-${_platform})
endif()
set(_dir "${CMAKE_BINARY_DIR}/agent-package")
set(_stage "${_dir}/payload")
install(TARGETS ${UPDRAFT_AGENT_PROGRAMS} RUNTIME DESTINATION bin COMPONENT agent-package EXCLUDE_FROM_ALL)
install(TARGETS ${UPDRAFT_AGENT_LIBRARIES} LIBRARY DESTINATION lib COMPONENT agent-package EXCLUDE_FROM_ALL NAMELINK_SKIP)
set(UPDRAFT_VERSION "${PROJECT_VERSION}")
configure_file("${PROJECT_SOURCE_DIR}/installer/updraft-agent.uds.in" "${_dir}/updraft.uds" @ONLY)
add_custom_target(updraft_agent_package
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${_stage}"
  COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --prefix "${_stage}" --config $<CONFIG> --component agent-package --strip
  COMMAND updraftctl package "${_dir}/updraft.uds" --payload "${_stage}" --platform ${_platform} -o "${CMAKE_BINARY_DIR}/updraft-${PROJECT_VERSION}-${_platform}.upkg"
  DEPENDS ${UPDRAFT_AGENT_PROGRAMS}
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  COMMENT "Building the agent's own update package"
  VERBATIM)
