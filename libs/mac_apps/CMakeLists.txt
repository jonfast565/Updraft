# What the agent and the packager both need to know about Mac applications: who signed one, what a disk image holds, and what an
# application says about itself. Everything is asked of the system's own tools; elsewhere the answer is "that needs a Mac".
updraft_add_library(mac_apps STATIC_TWIN
  SOURCES include/updraft/mac_apps/CodeSign.h src/CodeSign.cpp include/updraft/mac_apps/DiskImage.h src/DiskImage.cpp
          include/updraft/mac_apps/AppBundle.h src/AppBundle.cpp include/updraft/mac_apps/SigningIdentity.h src/SigningIdentity.cpp include/updraft/mac_apps/Tool.h src/Tool.cpp
  PUBLIC_LIBS Updraft::base)
if(APPLE)
  foreach(t updraft_mac_apps updraft_mac_apps_static)
    target_link_libraries(${t} PRIVATE "-framework CoreFoundation")   # AppBundle.cpp
  endforeach()
endif()
