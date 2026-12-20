updraft_add_library(setup_ui
  SOURCES include/updraft/setup_ui/SetupWizard.h src/SetupWizard.cpp
  PUBLIC_LIBS Updraft::setup Updraft::ui_style Qt6::Widgets
  PRIVATE_LIBS Updraft::io_qt Updraft::qt_convert Qt6::Network)

# Wizard translations (de, fr, es: machine-seeded, flagged for review). Optional: without Qt's LinguistTools the
# wizard simply stays English.
if(TARGET Qt6::lrelease)
  qt_add_lrelease(updraft_setup_ui
    TS_FILES translations/setup_ui_de.ts translations/setup_ui_fr.ts translations/setup_ui_es.ts
    QM_FILES_OUTPUT_VARIABLE _setup_ui_qm)
  qt_add_resources(updraft_setup_ui setup_ui_i18n PREFIX "/updraft/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${_setup_ui_qm})
  target_compile_definitions(updraft_setup_ui PRIVATE UPDRAFT_HAVE_TRANSLATIONS)
endif()
