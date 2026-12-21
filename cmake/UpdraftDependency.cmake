# updraft_dependency(Updraft::name target): Updraft::name forwards to a package's target. Not an ALIAS, because the
# package's own target may be an alias already (vcpkg's PCRE2::8BIT on Windows), and an alias of an alias is an error.
function(updraft_dependency name target)
  add_library(${name} INTERFACE IMPORTED GLOBAL)
  target_link_libraries(${name} INTERFACE ${target})
endfunction()
