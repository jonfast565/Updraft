# updraft_app_icon(<target> NAME <Name> TITLE <"What people call it"> [FLEET | PACKAGER | IDE] [DESKTOP <file.desktop.in>])
# Renders the app icon with updraft-icongen and attaches it the way each platform wants it:
#   macOS   <Name>.icns in the bundle's Resources (set MACOSX_BUNDLE_ICON_FILE yourself via the plist)
#   Windows an .ico linked in through a generated .rc, with the title and version (its notifications are called by them)
#   Linux   hicolor PNGs and an optional .desktop file, installed under share/
function(updraft_app_icon target)
  cmake_parse_arguments(A "FLEET;PACKAGER;IDE" "NAME;TITLE;DESKTOP" "" ${ARGN})
  set(_flag "")
  if(A_FLEET)
    set(_flag --fleet)
  elseif(A_PACKAGER)
    set(_flag --packager)
  elseif(A_IDE)
    set(_flag --ide)
  endif()
  set(_dir "${CMAKE_CURRENT_BINARY_DIR}")
  if(APPLE)
    set(_iconset "${_dir}/${A_NAME}.iconset")
    set(_icns "${_dir}/${A_NAME}.icns")
    add_custom_command(OUTPUT "${_icns}"
      COMMAND "${CMAKE_COMMAND}" -E rm -rf "${_iconset}"
      COMMAND updraft-icongen ${_flag} "${_iconset}"
      COMMAND iconutil -c icns -o "${_icns}" "${_iconset}"
      DEPENDS updraft-icongen
      COMMENT "Rendering ${A_NAME}.icns"
      VERBATIM)
    target_sources(${target} PRIVATE "${_icns}")
    set_source_files_properties("${_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  elseif(WIN32)
    set(_ico "${_dir}/${A_NAME}.ico")
    set(_rc "${_dir}/${A_NAME}.rc")
    # no desktop session at build time, and Qt's plugins are not deployed beside the helper
    add_custom_command(OUTPUT "${_ico}"
      COMMAND "${CMAKE_COMMAND}" -E env QT_QPA_PLATFORM=offscreen "QT_PLUGIN_PATH=${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}"
              $<TARGET_FILE:updraft-icongen> ${_flag} --ico "${_ico}"
      DEPENDS updraft-icongen
      COMMENT "Rendering ${A_NAME}.ico"
      VERBATIM)
    updraft_version_words(_words "${A_TITLE}")
    file(GENERATE OUTPUT "${_rc}" CONTENT "IDI_ICON1 ICON \"${_ico}\"
${_words}")
    set_source_files_properties("${_rc}" PROPERTIES OBJECT_DEPENDS "${_ico}")
    target_sources(${target} PRIVATE "${_rc}")
  else()
    set(_png "${_dir}/${A_NAME}-icons")
    add_custom_command(OUTPUT "${_png}/256x256.png"
      COMMAND updraft-icongen ${_flag} --png-dir "${_png}"
      DEPENDS updraft-icongen
      COMMENT "Rendering ${A_NAME} icon sizes"
      VERBATIM)
    add_custom_target(${target}-icons ALL DEPENDS "${_png}/256x256.png")
    add_dependencies(${target} ${target}-icons)
    set_target_properties(${target} PROPERTIES UPDRAFT_ICON_FOLDER "${A_NAME}-icons")   # for UpdraftAppPackages.cmake
    string(TOLOWER "${A_NAME}" _lower)
    foreach(s 16 24 32 48 64 128 256 512)
      install(FILES "${_png}/${s}x${s}.png" DESTINATION "share/icons/hicolor/${s}x${s}/apps" RENAME "${_lower}.png")
    endforeach()
    if(A_DESKTOP)
      install(FILES "${A_DESKTOP}" DESTINATION share/applications)
    endif()
  endif()
endfunction()

# What Windows shows as a program's title and version.
function(updraft_version_words out title)
  string(REPLACE "." "," _version "${PROJECT_VERSION}")
  set(${out} "1 VERSIONINFO
FILEVERSION ${_version},0
PRODUCTVERSION ${_version},0
BEGIN
  BLOCK \"StringFileInfo\"
  BEGIN
    BLOCK \"040904B0\"
    BEGIN
      VALUE \"FileDescription\", \"${title}\"
      VALUE \"FileVersion\", \"${PROJECT_VERSION}\"
      VALUE \"ProductName\", \"${title}\"
      VALUE \"ProductVersion\", \"${PROJECT_VERSION}\"
    END
  END
  BLOCK \"VarFileInfo\"
  BEGIN
    VALUE \"Translation\", 0x409, 1200
  END
END
" PARENT_SCOPE)
endfunction()

# updraft_program_version(<target> <title>): the same for a program without an icon. Elsewhere it says its version with --version only.
function(updraft_program_version target title)
  if(NOT WIN32)
    return()
  endif()
  set(_rc "${CMAKE_CURRENT_BINARY_DIR}/${target}-version.rc")
  updraft_version_words(_words "${title}")
  file(GENERATE OUTPUT "${_rc}" CONTENT "${_words}")
  target_sources(${target} PRIVATE "${_rc}")
endfunction()
