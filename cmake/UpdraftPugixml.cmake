# Provides the imported target Updraft::pugixml, linked statically so no app bundle or installer has to carry it.
# vcpkg and Homebrew both export pugixml::static (and pugixml::pugixml); a distro package may only have the latter.
if(TARGET Updraft::pugixml)
  return()
endif()

find_package(pugixml CONFIG REQUIRED)
foreach(_t pugixml::static pugixml::pugixml)
  if(TARGET ${_t})
    updraft_dependency(Updraft::pugixml ${_t})
    return()
  endif()
endforeach()
message(FATAL_ERROR "pugixml was found but exports no known target")
