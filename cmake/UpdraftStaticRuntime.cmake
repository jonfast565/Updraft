# The self-contained Windows programs (the setup stub, the self-update helper) carry the MSVC runtime (vcruntime140, msvcp140),
# so their single file starts on a fresh Windows, which has neither DLL. The universal C runtime stays the one Windows ships.
# Everything C++ in them has to be compiled for that: the static twins (UpdraftLibrary.cmake), which only these programs link.
# The C libraries, and pugixml as cmake/ports builds it, fit either.

# Compiles a target's objects for the runtime that is linked in.
function(updraft_static_runtime_objects target)
  if(MSVC)
    set_property(TARGET ${target} PROPERTY MSVC_RUNTIME_LIBRARY "$<IF:$<CONFIG:Debug>,MultiThreadedDebugDLL,MultiThreaded>")
  endif()
endfunction()

# The same for a program, and links it: the static runtime, but the C runtime's DLL.
function(updraft_static_runtime target)
  if(NOT MSVC)
    return()
  endif()
  updraft_static_runtime_objects(${target})
  # Every DLL it is linked to comes from System32: an installer is started from Downloads, where anybody's DLL may lie beside it.
  target_link_options(${target} PRIVATE /DEPENDENTLOADFLAG:0x800)
  set(_release "$<NOT:$<CONFIG:Debug>>")
  foreach(lib IN ITEMS msvcrt msvcprt vcruntime libucrt)
    target_link_options(${target} PRIVATE "$<${_release}:/NODEFAULTLIB:${lib}.lib>")
  endforeach()
  foreach(lib IN ITEMS libcmt libcpmt libvcruntime ucrt)
    target_link_libraries(${target} PRIVATE "$<${_release}:${lib}.lib>")
  endforeach()
endfunction()
