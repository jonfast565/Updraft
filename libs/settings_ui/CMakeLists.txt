# One setting of a machine as a form: the console changes the fleet's with it, the agent's window those of its own computer.
updraft_add_library(settings_ui MOC
  SOURCES include/updraft/settings_ui/SettingForm.h src/SettingForm.cpp include/updraft/settings_ui/SettingName.h src/SettingName.cpp
  PUBLIC_LIBS Updraft::settings Updraft::quick_style Updraft::ui_style Updraft::model Updraft::base Qt6::Quick Qt6::Widgets)
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(settings_ui URI Updraft.Settings QML ${_qml} NEEDS quick_style USES Updraft.Style)
