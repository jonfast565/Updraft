# updraft_add_library(<name>
#     [MOC]   it has classes with Q_OBJECT or QML types: their headers are among SOURCES
#     SOURCES a.cpp ...
#     PUBLIC_LIBS ...  PRIVATE_LIBS ...)
# Creates the SHARED library `updraft_<name>` (alias Updraft::<name>) with hidden default visibility and a generated
# <updraft/<name>/Export.h> providing UPDRAFT_<NAME>_EXPORT. Only annotated symbols are part of the library's ABI.
include(GenerateExportHeader)

function(updraft_add_library name)
  cmake_parse_arguments(L "STATIC_TWIN;MOC" "" "SOURCES;PUBLIC_LIBS;PRIVATE_LIBS" ${ARGN})
  set(target updraft_${name})
  string(TOUPPER "${name}" upper)

  add_library(${target} SHARED ${L_SOURCES})
  add_library(Updraft::${name} ALIAS ${target})
  set_target_properties(${target} PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
  if(L_MOC)
    set_target_properties(${target} PROPERTIES AUTOMOC ON)
  endif()
  # Only our own programs use them, so they have no version: it would make links beside the file, and a package neither carries a link nor
  # writes over one. The agent could not update itself.

  set(export_dir "${CMAKE_CURRENT_BINARY_DIR}/include")
  generate_export_header(${target}
    BASE_NAME UPDRAFT_${upper}
    EXPORT_FILE_NAME "${export_dir}/updraft/${name}/Export.h")

  target_include_directories(${target} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${export_dir}>)
  target_link_libraries(${target} PUBLIC ${L_PUBLIC_LIBS} PRIVATE ${L_PRIVATE_LIBS})

  # STATIC_TWIN also builds `updraft_<name>_static` (alias Updraft::<name>_static) from the same sources, linked only
  # against other twins, so a single-file installer needs no updraft_*.dll beside it. It is built when a program links it.
  # On Windows its objects are compiled apart: they export nothing and carry another runtime. Elsewhere they are the shared library's.
  if(L_STATIC_TWIN)
    set(twin ${target}_static)
    if(WIN32)
      add_library(${twin} STATIC EXCLUDE_FROM_ALL ${L_SOURCES})
    else()
      add_library(${twin} STATIC EXCLUDE_FROM_ALL $<TARGET_OBJECTS:${target}>)
      set_target_properties(${twin} PROPERTIES LINKER_LANGUAGE CXX)
    endif()
    add_library(Updraft::${name}_static ALIAS ${twin})
    set_target_properties(${twin} PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    target_compile_definitions(${twin} PUBLIC UPDRAFT_${upper}_STATIC_DEFINE)
    updraft_static_runtime_objects(${twin})
    target_include_directories(${twin} PUBLIC
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
      $<BUILD_INTERFACE:${export_dir}>)
    set(_pub "")
    set(_priv "")
    foreach(kind IN ITEMS PUBLIC PRIVATE)
      set(_out "")
      foreach(dep IN LISTS L_${kind}_LIBS)
        set(_mapped "${dep}")
        if(dep MATCHES "^Updraft::(.+)$")
          set(_dep_name "${CMAKE_MATCH_1}")
          if(NOT _dep_name IN_LIST UPDRAFT_THIRD_PARTY_TARGETS)
            if(NOT TARGET Updraft::${_dep_name}_static)
              message(FATAL_ERROR "${target}: STATIC_TWIN needs ${dep} to have a static twin too")
            endif()
            set(_mapped Updraft::${_dep_name}_static)
          endif()
        endif()
        list(APPEND _out ${_mapped})
      endforeach()
      if(kind STREQUAL "PUBLIC")
        set(_pub ${_out})
      else()
        set(_priv ${_out})
      endif()
    endforeach()
    target_link_libraries(${twin} PUBLIC ${_pub} PRIVATE ${_priv})
  endif()

  install(TARGETS ${target} LIBRARY DESTINATION lib RUNTIME DESTINATION bin ARCHIVE DESTINATION lib)
endfunction()
