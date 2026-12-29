add_executable(updraft-ide IdeApp.cpp IdeApp.h main.cpp)
target_link_libraries(updraft-ide PRIVATE Updraft::ide_ui Updraft::help_ui Updraft::ui_style Qt6::Widgets)
updraft_app_icon(updraft-ide NAME UpdraftIde TITLE "Updraft IDE" IDE DESKTOP "${CMAKE_CURRENT_SOURCE_DIR}/updraft-ide.desktop")
if(APPLE)
  set_target_properties(updraft-ide PROPERTIES OUTPUT_NAME "Updraft IDE" MACOSX_BUNDLE ON MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
                                                    MACOSX_BUNDLE_ICON_FILE UpdraftIde.icns)
endif()
if(WIN32)
  set_target_properties(updraft-ide PROPERTIES WIN32_EXECUTABLE ON)
endif()
install(TARGETS updraft-ide RUNTIME DESTINATION bin COMPONENT console BUNDLE DESTINATION . COMPONENT console)   # for whoever publishes, not for the machines
