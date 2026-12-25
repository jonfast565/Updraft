# A session on this machine's side, with what the agent offered: shared by the Updraft app (libs/ui) and the agent's helper for screens nobody
# sits at (apps/updraft-desk). Standard C++20.
updraft_add_library(desk_helper
  SOURCES include/updraft/desk_helper/OfferedSession.h src/OfferedSession.cpp include/updraft/desk_helper/DeskHelper.h src/DeskHelper.cpp
          include/updraft/desk_helper/HelperMain.h src/HelperMain.cpp
  PUBLIC_LIBS Updraft::client Updraft::desk Updraft::desk_net Updraft::io)
