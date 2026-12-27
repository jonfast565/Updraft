# Where the compilers of the old clients are: in build/ of this checkout or, for a worktree, in that of the main one.
function(updraft_shared_tools name out)
  get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../.." ABSOLUTE)
  if(NOT EXISTS "${root}/build/${name}")
    execute_process(COMMAND git rev-parse --path-format=absolute --git-common-dir WORKING_DIRECTORY "${root}"
      OUTPUT_VARIABLE common OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE failed)
    if(NOT failed)
      get_filename_component(root "${common}/.." ABSOLUTE)
    endif()
  endif()
  set(${out} "${root}/build/${name}" PARENT_SCOPE)
endfunction()
