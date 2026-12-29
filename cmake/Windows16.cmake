# 16-bit programs for Windows 3.1 that carry out 32-bit ones (apps/updraft9x/win16), with Open Watcom (tools/win9x/get-watcom.sh).
updraft_shared_tools(watcom UPDRAFT_WATCOM)
find_program(UPDRAFT_WPP wpp PATHS "${UPDRAFT_WATCOM}" PATH_SUFFIXES armo64 bino64 binl64 arml64 NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
if(NOT UPDRAFT_WPP)
  message(FATAL_ERROR "The programs for Windows 3.1 need Open Watcom: run tools/win9x/get-watcom.sh, or leave them out with -DUPDRAFT_WINDOWS31=OFF")
endif()
get_filename_component(_tools "${UPDRAFT_WPP}" DIRECTORY)
set(_win16 "${CMAKE_CURRENT_SOURCE_DIR}/win16")
set(UPDRAFT_TRACE31 0 CACHE STRING "To look for a fault on Windows 3.1: write so many calls of each program to C:\\TRACE16.TXT")
set(_watcom ${CMAKE_COMMAND} -E env "WATCOM=${UPDRAFT_WATCOM}" "PATH=${_tools}:$ENV{PATH}" "INCLUDE=${UPDRAFT_WATCOM}/h:${UPDRAFT_WATCOM}/h/win")

# The 32-bit side: no library of any kind, and at a fixed place.
enable_language(ASM)
add_library(flat16 OBJECT win16/flat/door.S win16/flat/Arg.h win16/flat/Bar.h win16/flat/Block.h win16/flat/ControlParts.h win16/flat/Controls.cpp win16/flat/Controls.h win16/flat/Dialogs.cpp win16/flat/Export.h win16/flat/Exports.h win16/flat/Files.cpp win16/flat/Files.h win16/flat/Function.cpp win16/flat/Function.h win16/flat/Gdi.cpp win16/flat/Holds.h win16/flat/Kernel.cpp win16/flat/Kind.h win16/flat/Libc.cpp win16/flat/List.cpp win16/flat/List.h win16/flat/Loader.cpp win16/flat/Loader.h win16/flat/Near.cpp win16/flat/Near.h win16/flat/Now.h win16/flat/Object.h win16/flat/Out.cpp win16/flat/Out.h win16/flat/Owner.h win16/flat/Pictures.h win16/flat/Piece.h win16/flat/Point16.h win16/flat/Rect16.h win16/flat/Registers.h win16/flat/Row.h win16/flat/Said.h win16/flat/Set16.h win16/flat/User.cpp win16/boot.h)
target_compile_features(flat16 PRIVATE cxx_std_20)
target_compile_definitions(flat16 PRIVATE _KERNEL32_= _USER32_= _GDI32_= WINCOMMCTRLAPI= _CRTIMP= $<$<BOOL:${UPDRAFT_TRACE31}>:UPDRAFT_TRACE=${UPDRAFT_TRACE31}>)
target_compile_options(flat16 PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Os -fno-exceptions -fno-rtti -fno-builtin -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables
  -fno-threadsafe-statics -mno-stack-arg-probe -ffunction-sections -Wall -Wno-attributes -Wno-cast-function-type>)
add_custom_command(OUTPUT flat16.bin VERBATIM COMMAND_EXPAND_LISTS DEPENDS flat16 $<TARGET_OBJECTS:flat16> win16/flat/flat.ld
  COMMAND ${CMAKE_CXX_COMPILER} -nostdlib -nostartfiles "-Wl,-T,${_win16}/flat/flat.ld" -Wl,-e,_head -Wl,--image-base,0x10000 -Wl,--gc-sections -Wl,-u,_fromNear -o flat16.exe $<TARGET_OBJECTS:flat16> -lgcc
  COMMAND ${CMAKE_OBJCOPY} -O binary flat16.exe flat16.bin)
add_custom_command(OUTPUT bridge16.obj near16.obj VERBATIM DEPENDS win16/near/bridge.asm win16/near/bridge.h win16/near/near.cpp win16/boot.h
  COMMAND ${_watcom} wasm -q -3p "${_win16}/near/bridge.asm" -fo=bridge16.obj
  COMMAND ${_watcom} wpp -bt=windows -mc -zW -zu -s -3 -os -w4 -we -zq "${_win16}/near/near.cpp" -fo=near16.obj)

# OUT.exe with the resources of RC. PROGRAM is a target, which goes into it, or the name of a file that lies beside it.
function(updraft_windows16 out rc program)
  get_filename_component(folder "${rc}" DIRECTORY)
  file(GLOB pictures CONFIGURE_DEPENDS "${folder}/*.bmp" "${folder}/*.ico" "${folder}/*.h")
  if(TARGET ${program})
    set(pack "${out}.ne" flat16.bin $<TARGET_FILE:${program}>)
  else()
    set(pack --beside ${program} "${out}.ne" flat16.bin)
    set(program "")
  endif()
  add_custom_command(OUTPUT ${out}.exe VERBATIM DEPENDS bridge16.obj near16.obj flat16.bin "${rc}" ${pictures} ${program} "${_made}/updraft_version.h" win16/include/commctrl.h "${UPDRAFT_ROOT}/tools/win9x/pack16.py"
    COMMAND ${_watcom} wlink option quiet system windows name ${out}.ne file near16.obj,bridge16.obj library windows option stack=24576 option heapsize=4096
      option modname=${out} option description 'Updraft, with parts of Open Watcom: source code under the Sybase Open Watcom Public License at github.com/open-watcom/open-watcom-v2' segment type code preload moveable segment type data preload moveable
    COMMAND ${CMAKE_COMMAND} -E chdir "${folder}" ${_watcom} wrc -q -r -bt=windows -dUPDRAFT_WIN16 "-i=${_win16}/include" "-i=${_made}" "-i=${UPDRAFT_WATCOM}/h" "-i=${UPDRAFT_WATCOM}/h/win" "${rc}" "-fo=${CMAKE_CURRENT_BINARY_DIR}/${out}.res"
    COMMAND ${_watcom} wrc -q -bt=windows ${out}.res ${out}.ne
    COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/win9x/pack16.py" ${pack} ${out}.exe)
  set_property(GLOBAL APPEND PROPERTY UPDRAFT_WINDOWS16 "${CMAKE_CURRENT_BINARY_DIR}/${out}.exe")
endfunction()
