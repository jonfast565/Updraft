# The help (help/) in the formats of the systems' own viewers. Made on a Mac with md4c (brew install md4c); what is missing is left out, and
# the programs then show the help in a window of their own.
#   updraft_help_pages   help/apple    pages with their index, which PackageMacApp.cmake puts into an app as its Help Book
#   updraft_help_chm     Updraft.chm   for Windows, by Free Pascal's chmcmd: a build there takes it as -DUPDRAFT_HELP_CHM=<file>
find_package(md4c CONFIG QUIET)
if(NOT md4c_FOUND)
  message(STATUS "No Help Book and no Updraft.chm: md4c not found (brew install md4c)")
  return()
endif()
add_subdirectory(libs/help_book)
add_subdirectory(apps/updraft-helpbook)
file(GLOB _articles CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/help/*.md" "${PROJECT_SOURCE_DIR}/help/contents.txt" "${PROJECT_SOURCE_DIR}/help/pictures/*.png")

find_program(UPDRAFT_HIUTIL hiutil)
if(UPDRAFT_HIUTIL)
  set(UPDRAFT_HELP_PAGES "${CMAKE_BINARY_DIR}/help/apple")
  # Tips searches the newer index, a Help Viewer before macOS 26 the older one.
  add_custom_command(OUTPUT "${UPDRAFT_HELP_PAGES}.made"
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${UPDRAFT_HELP_PAGES}"
    COMMAND updraft-helpbook apple "${PROJECT_SOURCE_DIR}/help" "${UPDRAFT_HELP_PAGES}"
    COMMAND "${UPDRAFT_HIUTIL}" -I corespotlight -Caf "${UPDRAFT_HELP_PAGES}/Updraft.cshelpindex" "${UPDRAFT_HELP_PAGES}"
    COMMAND "${UPDRAFT_HIUTIL}" -I lsm -Caf "${UPDRAFT_HELP_PAGES}/Updraft.helpindex" "${UPDRAFT_HELP_PAGES}"
    COMMAND ${CMAKE_COMMAND} -E touch "${UPDRAFT_HELP_PAGES}.made"
    DEPENDS updraft-helpbook ${_articles}
    COMMENT "Writing the Help Book"
    VERBATIM)
  add_custom_target(updraft_help_pages DEPENDS "${UPDRAFT_HELP_PAGES}.made")
endif()

find_program(UPDRAFT_CHMCMD chmcmd)
if(UPDRAFT_CHMCMD)
  set(_chm "${CMAKE_BINARY_DIR}/help/chm")
  add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/Updraft.chm"
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${_chm}"
    COMMAND updraft-helpbook chm "${PROJECT_SOURCE_DIR}/help" "${_chm}"
    COMMAND ${CMAKE_COMMAND} -E chdir "${_chm}" "${UPDRAFT_CHMCMD}" Updraft.hhp
    COMMAND ${CMAKE_COMMAND} -E copy "${_chm}/Updraft.chm" "${CMAKE_BINARY_DIR}/Updraft.chm"
    DEPENDS updraft-helpbook ${_articles}
    COMMENT "Compiling Updraft.chm"
    VERBATIM)
  add_custom_target(updraft_help_chm DEPENDS "${CMAKE_BINARY_DIR}/Updraft.chm")
endif()
