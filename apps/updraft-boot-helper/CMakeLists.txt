# The boot helper (libs/boot_helper): root's part of a boot server whose agent is a user's. Root must load nothing that other people can
# change, and on a Mac Homebrew's libraries belong to a person: this program brings everything it needs beyond the system's own.
add_executable(updraft-boot-helper Program.cpp main.cpp)
updraft_program_version(updraft-boot-helper "Updraft boot helper")
target_link_libraries(updraft-boot-helper PRIVATE Updraft::boot_helper_static)
set_target_properties(updraft-boot-helper PROPERTIES SKIP_BUILD_RPATH ON INSTALL_RPATH "")   # no folder of a person's to look for libraries in
updraft_static_runtime(updraft-boot-helper)
if(APPLE)
  foreach(_lib IN ITEMS sodium pugixml pcre2-8 idn2 unistring intl)
    find_library(UPDRAFT_ARCHIVE_${_lib} NAMES lib${_lib}.a)
    if(UPDRAFT_ARCHIVE_${_lib})
      target_link_options(updraft-boot-helper PRIVATE "${UPDRAFT_ARCHIVE_${_lib}}")   # before the shared ones, so found first
    endif()
  endforeach()
  target_link_options(updraft-boot-helper PRIVATE -Wl,-dead_strip -Wl,-dead_strip_dylibs)
endif()
install(TARGETS updraft-boot-helper RUNTIME DESTINATION bin COMPONENT agent)
