# The agent as a .deb: updraftd, updraftctl, the self-update helper and the libraries they use, in one private folder.
#   cmake --build BUILD --target updraft_agent_deb      -> BUILD/updraft-agent_<version>_<arch>.deb
# Build it on the oldest Debian it is for: the package asks for the library versions it was built with.
set(UPDRAFT_PACKAGE_MAINTAINER "Updraft <root@localhost>" CACHE STRING "Maintainer field of the Linux package")
set(_dir lib/updraft/agent)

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

set(_programs updraftd updraftctl updraft-swap updraft-desk)
set(_libraries "")
foreach(program IN LISTS _programs)
  updraft_own_libraries(${program} _libraries)
endforeach()
install(TARGETS ${_programs} RUNTIME DESTINATION ${_dir}/bin COMPONENT linux-agent)
install(TARGETS ${_libraries} LIBRARY DESTINATION ${_dir}/lib COMPONENT linux-agent NAMELINK_SKIP)
install(CODE "
  foreach(link IN ITEMS sbin/updraftd bin/updraftctl)
    get_filename_component(folder \"\${link}\" DIRECTORY)
    get_filename_component(name \"\${link}\" NAME)
    file(MAKE_DIRECTORY \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/\${folder}\")
    file(CREATE_LINK \"../${_dir}/bin/\${name}\" \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/\${link}\" SYMBOLIC)
  endforeach()" COMPONENT linux-agent)

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME updraft-agent)
set(CPACK_PACKAGE_VENDOR Updraft)
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Updraft update agent")
set(CPACK_PACKAGE_DESCRIPTION "Installs and rolls back software from signed channels, and carries out signed fleet commands.")
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_STRIP_FILES ON)
set(CPACK_COMPONENTS_ALL linux-agent)
set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_GROUPING ALL_COMPONENTS_IN_ONE)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${UPDRAFT_PACKAGE_MAINTAINER}")
set(CPACK_DEBIAN_PACKAGE_SECTION admin)
set(CPACK_DEBIAN_PACKAGE_DEPENDS ca-certificates)   # besides the libraries found below
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_SUGGESTS "dnsmasq-base, ipxe, libegl1, libgles2")   # the boot server role; the screen of some graphics cards
set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION ON)
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${PROJECT_SOURCE_DIR}/installer/linux/postinst;${PROJECT_SOURCE_DIR}/installer/linux/prerm;${PROJECT_SOURCE_DIR}/installer/linux/postrm")
set(_private "")
foreach(library IN LISTS _libraries)
  get_target_property(_at ${library} BINARY_DIR)
  list(APPEND _private "${_at}")
endforeach()
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS ${_private})
include(CPack)

find_program(UPDRAFT_DPKG_SHLIBDEPS dpkg-shlibdeps)
find_program(UPDRAFT_FILE file)
if(NOT UPDRAFT_DPKG_SHLIBDEPS OR NOT UPDRAFT_FILE)
  message(STATUS "No updraft_agent_deb target: it needs dpkg-dev and file")
  return()
endif()
add_custom_target(updraft_agent_deb
  COMMAND ${CMAKE_CPACK_COMMAND} -G DEB --config "${CMAKE_BINARY_DIR}/CPackConfig.cmake" -B "${CMAKE_BINARY_DIR}"
  DEPENDS ${_programs}
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  COMMENT "Building the agent's .deb"
  VERBATIM)
