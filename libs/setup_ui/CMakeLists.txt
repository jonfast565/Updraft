# The setup windows in Qt Quick: the wizard for a SetupSession, "Preparing setup", and why setup can't start.
set(_classes ActivityLog FolderCheck KeyCheck PictureItem RunProgress ScriptField ScriptPage SetupNotices SetupPages SetupQuestion SetupRun
             SetupWindow SetupWizard SetupWords Translations)
set(_sources include/updraft/setup_ui/SetupPage.h)
foreach(class IN LISTS _classes)
  list(APPEND _sources include/updraft/setup_ui/${class}.h src/${class}.cpp)
endforeach()
updraft_add_library(setup_ui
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
