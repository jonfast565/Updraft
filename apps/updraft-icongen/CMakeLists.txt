# Build-time helper: renders the brand mark into a macOS .iconset (and, with --preview, a sheet of every glyph).
add_executable(updraft-icongen main.cpp)
target_link_libraries(updraft-icongen PRIVATE Updraft::ui_style Qt6::Widgets)
