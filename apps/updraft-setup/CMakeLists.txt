add_executable(updraft-setup NoWizardNotice.cpp PrintHost.cpp SetupMain.cpp SetupMain.h main.cpp)
updraft_program_version(updraft-setup "Updraft Setup")
target_link_libraries(updraft-setup PRIVATE Updraft::setup Updraft::setup_ui Updraft::ui_style Qt6::Widgets)
install(TARGETS updraft-setup RUNTIME DESTINATION bin COMPONENT agent)   # the tray's Change… opens it
