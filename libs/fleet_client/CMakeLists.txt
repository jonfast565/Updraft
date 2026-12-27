updraft_add_library(fleet_client
  SOURCES include/updraft/fleet_client/FleetClient.h src/FleetClient.cpp
          include/updraft/fleet_client/ApiCalls.h src/ApiCalls.cpp include/updraft/fleet_client/SavedSession.h include/updraft/fleet_client/Session.h src/SavedSession.cpp src/Session.cpp
          include/updraft/fleet_client/ServerText.h src/ServerText.cpp
          include/updraft/fleet_client/SignIn.h src/SignIn.cpp src/CallbackListener.cpp src/CallbackListener.h
  PUBLIC_LIBS Updraft::live Updraft::io Updraft::base Updraft::secret_store
  PRIVATE_LIBS Updraft::httpserver)
