add_executable(updraft-packager PackagerApp.cpp PackagerApp.h main.cpp)
target_link_libraries(updraft-packager PRIVATE Updraft::packager_ui Updraft::help_ui Updraft::ui_style Qt6::Widgets)
updraft_app_icon(updraft-packager NAME UpdraftPackager TITLE "Updraft Packager" PACKAGER DESKTOP "${CMAKE_CURRENT_SOURCE_DIR}/updraft-packager.desktop")
if(APPLE)
  set_target_properties(updraft-packager PROPERTIES OUTPUT_NAME "Updraft Packager" MACOSX_BUNDLE ON MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
                                                    MACOSX_BUNDLE_ICON_FILE UpdraftPackager.icns)
endif()
if(WIN32)
  set_target_properties(updraft-packager PROPERTIES WIN32_EXECUTABLE ON)
endif()
updraft_codesign(updraft-packager)
install(TARGETS updraft-packager RUNTIME DESTINATION bin COMPONENT console BUNDLE DESTINATION . COMPONENT console)   # for whoever publishes, not for the machines
