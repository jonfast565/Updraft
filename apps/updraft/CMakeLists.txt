add_executable(updraft main.cpp)
target_link_libraries(updraft PRIVATE Updraft::ui Updraft::ui_style Updraft::agent Updraft::core Qt6::Widgets)
if(APPLE)
  # App icon: the brand mark rendered by updraft-icongen at every size iconutil wants, packed into Updraft.icns.
  set(_iconset "${CMAKE_CURRENT_BINARY_DIR}/Updraft.iconset")
  set(_icns "${CMAKE_CURRENT_BINARY_DIR}/Updraft.icns")
  add_custom_command(OUTPUT "${_icns}"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${_iconset}"
    COMMAND updraft-icongen "${_iconset}"
    COMMAND iconutil -c icns -o "${_icns}" "${_iconset}"
    DEPENDS updraft-icongen
    COMMENT "Rendering Updraft.icns"
    VERBATIM)
  target_sources(updraft PRIVATE "${_icns}")
  set_source_files_properties("${_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(updraft PROPERTIES MACOSX_BUNDLE ON MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
                                           MACOSX_BUNDLE_ICON_FILE Updraft.icns)
endif()
if(WIN32)
  set_target_properties(updraft PROPERTIES WIN32_EXECUTABLE ON)
endif()
install(TARGETS updraft RUNTIME DESTINATION bin BUNDLE DESTINATION .)
