add_executable(updraft-fleet MainConsole.cpp Presence.cpp main.cpp)
target_link_libraries(updraft-fleet PRIVATE Updraft::fleet_ui Updraft::help_ui Updraft::fleet_client Updraft::ui_style Updraft::notify Qt6::Widgets)
updraft_app_icon(updraft-fleet NAME UpdraftFleet TITLE "Updraft Fleet" FLEET DESKTOP "${CMAKE_CURRENT_SOURCE_DIR}/updraft-fleet.desktop")
if(APPLE)
  set_target_properties(updraft-fleet PROPERTIES OUTPUT_NAME "Updraft Fleet" MACOSX_BUNDLE ON MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
                                                 MACOSX_BUNDLE_ICON_FILE UpdraftFleet.icns)
endif()
if(WIN32)
  set_target_properties(updraft-fleet PROPERTIES WIN32_EXECUTABLE ON)
endif()
updraft_codesign(updraft-fleet)
install(TARGETS updraft-fleet RUNTIME DESTINATION bin COMPONENT console BUNDLE DESTINATION . COMPONENT console)   # not in the agent installers
