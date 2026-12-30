# The look of the Qt Quick windows: colours and type for light and dark, the controls, the frame every window shares
# (sidebar, list, detail), and an engine that loads nothing from the network.
set(_quick_private)
if(APPLE)
  set(_quick_private "-framework AppKit")
  set(_motion src/MotionMac.mm)
else()
  set(_motion src/Motion.cpp)
endif()
updraft_add_library(quick_style MOC
  SOURCES include/updraft/quick_style/Activity.h src/Activity.cpp include/updraft/quick_style/RowsModel.h src/RowsModel.cpp include/updraft/quick_style/PickModel.h src/PickModel.cpp include/updraft/quick_style/Palette.h src/Palette.cpp include/updraft/quick_style/Look.h src/Look.cpp
          include/updraft/quick_style/Theme.h src/Theme.cpp include/updraft/quick_style/Motion.h ${_motion}
          include/updraft/quick_style/BrandItem.h include/updraft/quick_style/IconItem.h src/BrandItem.cpp src/IconItem.cpp include/updraft/quick_style/ReleaseNotes.h src/NotesStyle.cpp src/ReleaseNotes.cpp include/updraft/quick_style/ArticleText.h src/ArticleText.cpp include/updraft/quick_style/HelpDoor.h src/HelpDoor.cpp
          include/updraft/quick_style/KeyedList.h src/KeyedList.cpp include/updraft/quick_style/PictureItem.h include/updraft/quick_style/PictureShelf.h src/PictureItem.cpp src/PictureShelf.cpp
          include/updraft/quick_style/Engine.h src/Engine.cpp src/NoNetwork.cpp include/updraft/quick_style/Graphics.h src/Graphics.cpp
          include/updraft/quick_style/WindowPlace.h src/WindowPlace.cpp include/updraft/quick_style/PaneSizes.h src/PaneSizes.cpp
  PUBLIC_LIBS Updraft::ui_style Qt6::Quick Qt6::QuickTemplates2
  PRIVATE_LIBS Updraft::base Updraft::pictures Updraft::model ${_quick_private})
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
# Qt's description of QtQuick.Templates asks for a plugin, though the types are in the library we link. Ours does not, so an
# installed app needs no QML folders beside it (macdeployqt would add all of Qt Quick's, over 100 MB).
set_source_files_properties(modules/QtQuick.Templates.qmldir PROPERTIES QT_RESOURCE_ALIAS QtQuick/Templates/qmldir)
qt_add_resources(updraft_quick_style qt_modules PREFIX /updraft/modules FILES modules/QtQuick.Templates.qmldir)
updraft_add_qml(quick_style URI Updraft.Style QML ${_qml})
