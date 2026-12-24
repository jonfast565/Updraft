# The installer script IDE: script, form designer, problems, preview and build in one window, shown by updraft-ide and by the
# fleet console.
updraft_add_library(ide_ui
  SOURCES include/updraft/ide_ui/UdsLanguage.h src/UdsLanguage.cpp include/updraft/ide_ui/FormCanvas.h src/FormCanvas.cpp
          include/updraft/ide_ui/FormDesigner.h src/FormDesigner.cpp include/updraft/ide_ui/ScriptBuild.h src/ScriptBuild.cpp
          include/updraft/ide_ui/WizardFrame.h src/WizardFrame.cpp include/updraft/ide_ui/RequirementsPanel.h src/RequirementsPanel.cpp
          include/updraft/ide_ui/BuildDialog.h src/BuildDialog.cpp include/updraft/ide_ui/IdeWindow.h src/IdeWindow.cpp
  PUBLIC_LIBS Updraft::code_edit Updraft::uds_lang Updraft::uds_runtime Updraft::packager_ui Updraft::ui_style Qt6::Widgets
  PRIVATE_LIBS Updraft::package Updraft::setup Updraft::setup_ui)
