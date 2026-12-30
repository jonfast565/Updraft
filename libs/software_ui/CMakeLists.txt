# Software as people browse it, in icon view and list view: the agent's "Get software" and the console's catalogue.
updraft_add_library(software_ui MOC
  SOURCES include/updraft/software_ui/SoftwareShelf.h src/SoftwareShelf.cpp
  PUBLIC_LIBS Updraft::quick_style Updraft::ui_style Updraft::model Updraft::base Qt6::Quick)
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(software_ui URI Updraft.Software QML ${_qml} NEEDS quick_style USES Updraft.Style)
