# The agent as a package of its own, by which agents update themselves (docs/self-update.md):
#   cmake --build BUILD --target updraft_agent_package   -> BUILD/updraft-<version>-<platform>.upkg
# On Windows it holds the same as `agent_package`, so that an uninstall still finds everything (UpdraftWindowsInstaller.cmake).
# The project's own libraries behind a target, through all of its links. Static ones count on the way: what they use is loaded
# by the program that they are in.
function(updraft_libraries_behind target out)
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
    if(link MATCHES "^updraft_" AND NOT link IN_LIST found)
      list(APPEND found ${link})
      updraft_libraries_behind(${link} found)
    endif()
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

# The shared ones of them, which a package has to carry (tests/packaged_libraries.cmake).
function(updraft_own_libraries target out)
  set(behind "")
  updraft_libraries_behind(${target} behind)
  set(found ${${out}})
  foreach(library IN LISTS behind)
    get_target_property(type ${library} TYPE)
    if(type STREQUAL "SHARED_LIBRARY" AND NOT library IN_LIST found)
      list(APPEND found ${library})
    endif()
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

# The folders those libraries are built in, as one argument of a command: a plain list would fall apart where a variable carries the command.
function(updraft_library_folders out)
  set(folders "")
  foreach(target IN LISTS ARGN)
    set(own "")
    updraft_own_libraries(${target} own)
    foreach(library IN LISTS own)
      list(APPEND folders "$<TARGET_FILE_DIR:${library}>")
    endforeach()
  endforeach()
  list(REMOVE_DUPLICATES folders)
  list(JOIN folders "$<SEMICOLON>" folders)
  set(${out} "${folders}" PARENT_SCOPE)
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
install(DIRECTORY "${PROJECT_SOURCE_DIR}/installer/licences" DESTINATION bin COMPONENT agent-package EXCLUDE_FROM_ALL)
set(UPDRAFT_VERSION "${PROJECT_VERSION}")
configure_file("${PROJECT_SOURCE_DIR}/installer/updraft-agent.uds.in" "${_dir}/updraft.uds" @ONLY)
# The libraries of others come along, too: a Mac has none that an agent could count on, and on Linux Updraft Setup is for every distribution.
if(APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  updraft_library_folders(_folders ${UPDRAFT_AGENT_PROGRAMS})
  set(_programs "")
  foreach(program IN LISTS UPDRAFT_AGENT_PROGRAMS)
    list(APPEND _programs "$<TARGET_FILE:${program}>")
  endforeach()
  list(JOIN _programs "$<SEMICOLON>" _programs)
  set(_staged COMMAND ${CMAKE_COMMAND} "-DPROGRAMS=${_programs}" "-DOUT=${_stage}" "-DVERSION=${PROJECT_VERSION}" "-DLIBRARIES=${_folders}"
                                       "-DIDENTITY=${UPDRAFT_CODESIGN_IDENTITY}" -P "${PROJECT_SOURCE_DIR}/cmake/PackageProgram.cmake")
else()
  set(_staged COMMAND ${CMAKE_COMMAND} -E rm -rf "${_stage}"
              COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --prefix "${_stage}" --config $<CONFIG> --component agent-package --strip)
endif()
add_custom_target(updraft_agent_package
  ${_staged}
  COMMAND updraftctl package "${_dir}/updraft.uds" --payload "${_stage}" --platform ${_platform} -o "${CMAKE_BINARY_DIR}/updraft-${PROJECT_VERSION}-${_platform}.upkg"
  DEPENDS ${UPDRAFT_AGENT_PROGRAMS}
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  COMMENT "Building the agent's own update package"
  VERBATIM)

# What is packed is what the programs load. Without this a missing library shows only on somebody else's computer.
if(UPDRAFT_BUILD_TESTS)
  foreach(program IN LISTS UPDRAFT_AGENT_PROGRAMS ITEMS updraft-fleet-server)
    set(own "")
    updraft_own_libraries(${program} own)
    set(files "")
    foreach(library IN LISTS own)
      list(APPEND files "$<TARGET_FILE_NAME:${library}>")
    endforeach()
    list(JOIN files "$<SEMICOLON>" files)
    add_test(NAME packaged_libraries.${program} COMMAND ${CMAKE_COMMAND} "-DBIN=$<TARGET_FILE:${program}>" "-DPACKED=${files}"
             -P "${PROJECT_SOURCE_DIR}/tests/packaged_libraries.cmake")
  endforeach()
endif()
