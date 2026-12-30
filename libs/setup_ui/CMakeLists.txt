# The setup windows in Qt Quick: the wizard for a SetupSession, "Preparing setup", and why setup can't start.
set(_sources include/updraft/setup_ui/SetupPage.h)
list(APPEND _sources
  include/updraft/setup_ui/ActivityLog.h src/ActivityLog.cpp
  include/updraft/setup_ui/FolderCheck.h src/FolderCheck.cpp
  include/updraft/setup_ui/KeyCheck.h src/KeyCheck.cpp
  include/updraft/setup_ui/PictureItem.h src/PictureItem.cpp
  include/updraft/setup_ui/RunProgress.h src/RunProgress.cpp
  include/updraft/setup_ui/ScriptField.h src/ScriptField.cpp
  include/updraft/setup_ui/ScriptPage.h src/ScriptPage.cpp
  include/updraft/setup_ui/Preparing.h include/updraft/setup_ui/Refusal.h src/Preparing.cpp src/Refusal.cpp
  include/updraft/setup_ui/FinishPage.h include/updraft/setup_ui/FolderPage.h include/updraft/setup_ui/LicensePage.h include/updraft/setup_ui/ProgressPage.h include/updraft/setup_ui/SectionChoice.h include/updraft/setup_ui/SectionsPage.h include/updraft/setup_ui/WelcomePage.h src/FinishPage.cpp src/FolderPage.cpp src/LicensePage.cpp src/SectionChoice.cpp src/SectionsPage.cpp src/WelcomePage.cpp
  include/updraft/setup_ui/SetupQuestion.h src/SetupQuestion.cpp
  include/updraft/setup_ui/SetupRun.h src/SetupRun.cpp
  include/updraft/setup_ui/SetupWindow.h src/SetupWindow.cpp
  include/updraft/setup_ui/SetupWizard.h src/SetupWizard.cpp
  include/updraft/setup_ui/Mode.h include/updraft/setup_ui/SetupWords.h src/SetupWords.cpp
  include/updraft/setup_ui/Translations.h src/Translations.cpp)
updraft_add_library(setup_ui MOC
  SOURCES ${_sources}
  PUBLIC_LIBS Updraft::setup Updraft::ui_style Updraft::quick_style Updraft::io Qt6::Network Qt6::Quick
  PRIVATE_LIBS Updraft::io_qt Updraft::qt_convert Qt6::Widgets)   # Widgets: the system's file dialogs
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(setup_ui URI Updraft.Setup QML ${_qml} NEEDS quick_style)

# Wizard translations (de, fr, es: machine-seeded, flagged for review). Optional: without Qt's LinguistTools the
# wizard simply stays English.
if(TARGET Qt6::lrelease)
  qt_add_lrelease(updraft_setup_ui
    TS_FILES translations/setup_ui_de.ts translations/setup_ui_fr.ts translations/setup_ui_es.ts
    QM_FILES_OUTPUT_VARIABLE _setup_ui_qm)
  qt_add_resources(updraft_setup_ui setup_ui_i18n PREFIX "/updraft/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${_setup_ui_qm})
  target_compile_definitions(updraft_setup_ui PRIVATE UPDRAFT_HAVE_TRANSLATIONS)
endif()
