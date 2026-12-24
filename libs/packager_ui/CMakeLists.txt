# The packager's screen: models and QML (module Updraft.Packager), shown by the updraft-packager app in a window of its own and
# by the fleet console as a page. PackagerView and what it is made of are the widgets the console's old window still shows.
updraft_add_library(packager_ui
  SOURCES include/updraft/packager_ui/PathPicker.h src/PathPicker.cpp include/updraft/packager_ui/KeyModel.h src/KeyModel.cpp
          include/updraft/packager_ui/RecipeModel.h src/RecipeModel.cpp include/updraft/packager_ui/OutputModel.h src/OutputModel.cpp
          include/updraft/packager_ui/Maker.h src/Maker.cpp include/updraft/packager_ui/PackagerDesk.h src/PackagerDesk.cpp
          include/updraft/packager_ui/PackagerWindow.h src/PackagerWindow.cpp
          include/updraft/packager_ui/PackagerView.h src/PackagerView.cpp include/updraft/packager_ui/DropArea.h src/DropArea.cpp
          include/updraft/packager_ui/RecipeForm.h src/RecipeForm.cpp include/updraft/packager_ui/OutputForm.h src/OutputForm.cpp
          include/updraft/packager_ui/PathEdit.h src/PathEdit.cpp include/updraft/packager_ui/KeyField.h src/KeyField.cpp
  PUBLIC_LIBS Updraft::packager Updraft::github Updraft::keys Updraft::ui_style Updraft::quick_style Qt6::Widgets Qt6::Quick)
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(packager_ui URI Updraft.Packager QML ${_qml} NEEDS quick_style)
