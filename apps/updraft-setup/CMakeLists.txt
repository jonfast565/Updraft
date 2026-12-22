add_executable(updraft-setup main.cpp)
target_link_libraries(updraft-setup PRIVATE Updraft::setup Updraft::setup_ui Updraft::ui_style Qt6::Widgets)
install(TARGETS updraft-setup RUNTIME DESTINATION bin COMPONENT agent)   # the tray's Change… opens it
