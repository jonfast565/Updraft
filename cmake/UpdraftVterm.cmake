# Provides the imported target Updraft::vterm (libvterm, the terminal emulation of the console's Terminal window).
# On Windows it is vcpkg's static one, built by cmake/ports/libvterm; elsewhere Homebrew's or the distribution's.
if(TARGET Updraft::vterm)
  return()
endif()

find_path(UPDRAFT_VTERM_INCLUDE vterm.h)
find_library(UPDRAFT_VTERM_LIBRARY NAMES vterm)
if(NOT UPDRAFT_VTERM_INCLUDE OR NOT UPDRAFT_VTERM_LIBRARY)
  message(FATAL_ERROR "libvterm was not found, which the fleet console's terminal needs: brew install libvterm, or apt install libvterm-dev")
endif()
add_library(updraft_vterm_external UNKNOWN IMPORTED)
set_target_properties(updraft_vterm_external PROPERTIES IMPORTED_LOCATION "${UPDRAFT_VTERM_LIBRARY}"
                                                        INTERFACE_INCLUDE_DIRECTORIES "${UPDRAFT_VTERM_INCLUDE}")
updraft_dependency(Updraft::vterm updraft_vterm_external)
