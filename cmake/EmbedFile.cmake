# updraft_embed_file(SOURCE.cpp FILE FUNCTION): a source that holds the bytes of FILE, as `std::string_view FUNCTION()`; empty when there is no
# such file while CMake configures. Also the script that writes it: cmake -DFILE= -DTO= -DFUNCTION= -P EmbedFile.cmake
if(CMAKE_SCRIPT_MODE_FILE)
  set(_hex "")
  if(FILE)
    file(READ "${FILE}" _hex HEX)
  endif()
  string(LENGTH "${_hex}" _size)
  math(EXPR _size "${_size} / 2")
  string(REGEX REPLACE "(................................)" "\\1\n" _hex "${_hex}")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _hex "${_hex}")
  file(WRITE "${TO}" "#include <string_view>\n\nstatic const unsigned char kBytes[] = {\n${_hex}0};\n\nstd::string_view ${FUNCTION}()\n{\n    return { reinterpret_cast<const char*>(kBytes), ${_size} };\n}\n")
  return()
endif()
include_guard(GLOBAL)
set(_updraft_embed "${CMAKE_CURRENT_LIST_FILE}")

function(updraft_embed_file source file function)
  if(NOT EXISTS "${file}")
    set(file "")
  endif()
  add_custom_command(OUTPUT "${source}" VERBATIM DEPENDS ${file} "${_updraft_embed}"
    COMMAND ${CMAKE_COMMAND} "-DFILE=${file}" "-DTO=${source}" "-DFUNCTION=${function}" -P "${_updraft_embed}")
endfunction()
