# Lint: windows are Qt Quick. Usage: cmake -DSRC=<source> -P widget_lint.cmake
# The libraries with windows use no widgets: a question is a sheet of the window it belongs to. What stays is the system's own:
# the tray icon with its menu (QSystemTrayIcon, QMenu) and its file and colour dialogs (QFileDialog, QColorDialog).
set(LIBS code_edit fleet_ui help_ui ide_ui packager_ui quick_style settings_ui setup_ui software_ui ui ui_style)
set(widgets "Widget|Dialog|MessageBox|MainWindow|Wizard|InputDialog|ProgressDialog|ErrorMessage|Frame|GroupBox|Label|AbstractButton|PushButton|ToolButton|CheckBox|RadioButton|ComboBox|LineEdit|SpinBox|TextEdit|PlainTextEdit|TextBrowser|ListWidget|TableWidget|TreeWidget|ListView|TableView|TreeView|TabWidget|StackedWidget|ScrollArea|Splitter|StyledItemDelegate|VBoxLayout|HBoxLayout|FormLayout|GridLayout|StackedLayout")
foreach(lib IN LISTS LIBS)
  file(GLOB_RECURSE files "${SRC}/libs/${lib}/*.h" "${SRC}/libs/${lib}/*.cpp" "${SRC}/libs/${lib}/*.mm")
  if(NOT files)
    message(SEND_ERROR "no sources found under libs/${lib}")
  endif()
  foreach(f IN LISTS files)
    file(STRINGS "${f}" lines REGEX "(^|[^A-Za-z0-9_])Q(${widgets})([^A-Za-z0-9_]|$)")
    if(lines)
      message(SEND_ERROR "${f}: ask in a sheet of the Qt Quick window, not with widgets: ${lines}")
    endif()
  endforeach()
endforeach()
