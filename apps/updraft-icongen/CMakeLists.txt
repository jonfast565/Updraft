# Build-time helper: renders the brand mark into a macOS .iconset (and, with --preview, a sheet of every glyph).
add_executable(updraft-icongen IcoWriter.cpp IconGenerator.cpp IconGenerator.h main.cpp)
target_link_libraries(updraft-icongen PRIVATE Updraft::ui_style Qt6::Widgets)
if(WIN32)
  # it runs during the build: its DLLs (Qt's included) beside it, as Windows finds them nowhere else
  add_custom_command(TARGET updraft-icongen POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:updraft-icongen> $<TARGET_FILE_DIR:updraft-icongen>
    COMMAND_EXPAND_LISTS)
endif()
