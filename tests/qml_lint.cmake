# Lint of the Qt Quick windows. Usage: cmake -DSRC=<source> -DQML=<build>/qml -DQMLLINT=<qmllint> -P qml_lint.cmake
# Text from outside (names, errors, a machine's output) must never be read as markup, so every text goes through UText,
# USelectable or UNotes. No QtQuick.Controls: an installed app does not have it. Then qmllint, with no warning allowed.
file(GLOB files "${SRC}/libs/*/qml/*.qml")
if(NOT files)
  message(FATAL_ERROR "no QML found under ${SRC}/libs")
endif()
foreach(f IN LISTS files)
  get_filename_component(name "${f}" NAME)
  if(name STREQUAL "ScriptPad.qml")   # the script editor: a text area by itself, so plain by its own word
    file(STRINGS "${f}" lines REGEX "textFormat: TextEdit.PlainText")
    if(NOT lines)
      message(SEND_ERROR "${f}: its text must be TextEdit.PlainText")
    endif()
  elseif(NOT name MATCHES "^(UText|USelectable|UNotes)\\.qml$")
    file(STRINGS "${f}" lines REGEX "(^|[^A-Za-z.])(T\\.)?(Text|Label|TextEdit|TextArea)[ ]*{|textFormat|RichText|StyledText|MarkdownText")
    if(lines)
      message(SEND_ERROR "${f}: use UText, USelectable or UNotes: ${lines}")
    endif()
  endif()
  file(STRINGS "${f}" lines REGEX "radius")   # the look: square corners and thin lines
  if(lines)
    message(SEND_ERROR "${f}: nothing in our windows is rounded: ${lines}")
  endif()
  file(STRINGS "${f}" lines REGEX "^import QtQuick\\.(Controls|Layouts|Dialogs|Effects)|https?://|XMLHttpRequest")
  if(lines)
    message(SEND_ERROR "${f}: not available in an installed app, or loads from outside: ${lines}")
  endif()
endforeach()
file(GLOB_RECURSE built "${QML}/Updraft/*.qml")   # the copies beside their module's description
execute_process(COMMAND "${QMLLINT}" -W 0 -I "${QML}" ${built} RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT code EQUAL 0)
  message(SEND_ERROR "qmllint:\n${out}")
endif()
