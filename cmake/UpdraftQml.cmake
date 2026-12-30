# updraft_add_qml(<name> URI <Updraft.Name> QML a.qml ... [NEEDS <name> ...] [USES <Updraft.Name> ...])
# Gives the library updraft_<name> a QML module. The QML is compiled into the library, which registers its types itself:
# there is no plugin to install beside it. NEEDS names the libraries whose modules it imports, USES the modules whose types
# its own C++ types have as properties.
function(updraft_add_qml name)
  cmake_parse_arguments(Q "" "URI" "QML;NEEDS;USES" ${ARGN})
  set(target updraft_${name})
  string(REPLACE "." "/" path "${Q_URI}")
  set(root "${CMAKE_BINARY_DIR}/qml")
  # the generated registration includes the headers by their bare names
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include/updraft/${name}")
  foreach(file IN LISTS Q_QML)
    get_filename_component(base "${file}" NAME)
    set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${base}")
  endforeach()
  qt_add_qml_module(${target}
    URI ${Q_URI} VERSION 1.0
    QML_FILES ${Q_QML}
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${root}/${path}"
    IMPORT_PATH "${root}"
    DEPENDENCIES QtQuick ${Q_USES}   # its C++ types have colours and items
    NO_PLUGIN)
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")   # a debug build compiles the QML to byte code only; a release compiles it to C++, too
    set_target_properties(${target} PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
  endif()
  foreach(need IN LISTS Q_NEEDS)
    add_dependencies(${target} updraft_${need})
  endforeach()
endfunction()
