# updraft_add_library(<name>
#     SOURCES a.cpp ... (headers needing moc may be listed too)
#     PUBLIC_LIBS ...  PRIVATE_LIBS ...)
# Creates the SHARED library `updraft_<name>` (alias Updraft::<name>) with hidden default visibility and a generated
# <updraft/<name>/Export.h> providing UPDRAFT_<NAME>_EXPORT. Only annotated symbols are part of the library's ABI.
include(GenerateExportHeader)

function(updraft_add_library name)
  cmake_parse_arguments(L "STATIC_TWIN" "" "SOURCES;PUBLIC_LIBS;PRIVATE_LIBS" ${ARGN})
  set(target updraft_${name})
  string(TOUPPER "${name}" upper)

  add_library(${target} SHARED ${L_SOURCES})
  add_library(Updraft::${name} ALIAS ${target})
  set_target_properties(${target} PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
  # Only our own programs use them. There a version would make links beside the file, and a package neither carries a link nor writes over
  # one, so the agent could not update itself.
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT HAIKU)
    set_target_properties(${target} PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION 0)
  endif()

  set(export_dir "${CMAKE_CURRENT_BINARY_DIR}/include")
  generate_export_header(${target}
    BASE_NAME UPDRAFT_${upper}
    EXPORT_FILE_NAME "${export_dir}/updraft/${name}/Export.h")

  target_include_directories(${target} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${export_dir}>)
  target_link_libraries(${target} PUBLIC ${L_PUBLIC_LIBS} PRIVATE ${L_PRIVATE_LIBS})

  # STATIC_TWIN also builds `updraft_<name>_static` (alias Updraft::<name>_static) from the same sources, linked only
  # against other twins, so a single-file installer needs no updraft_*.dll beside it.
  if(L_STATIC_TWIN)
    set(twin ${target}_static)
    add_library(${twin} STATIC ${L_SOURCES})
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
