# The packager's screen: one widget, shown by the updraft-packager app in a window of its own and by the fleet console as a page.
updraft_add_library(packager_ui
  SOURCES include/updraft/packager_ui/PackagerView.h src/PackagerView.cpp include/updraft/packager_ui/DropArea.h src/DropArea.cpp
          include/updraft/packager_ui/RecipeForm.h src/RecipeForm.cpp include/updraft/packager_ui/OutputForm.h src/OutputForm.cpp
          include/updraft/packager_ui/PathEdit.h src/PathEdit.cpp include/updraft/packager_ui/KeyField.h src/KeyField.cpp include/updraft/packager_ui/BackgroundJob.h src/BackgroundJob.cpp
  PUBLIC_LIBS Updraft::packager Updraft::keys Updraft::ui_style Qt6::Widgets)
