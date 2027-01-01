# How a machine or a console finds its fleet server on the local network: the question, the answer, and what proves it.
# Standard C++20 without any network: the old clients compile it too. What sends it is libs/discover_net and each old client's own.
updraft_add_library(discover
  SOURCES include/updraft/discover/Question.h include/updraft/discover/Place.h include/updraft/discover/Answer.h include/updraft/discover/FoundPlace.h include/updraft/discover/FleetPapers.h src/Question.cpp src/Place.cpp src/Answer.cpp src/FoundPlace.cpp src/FleetPapers.cpp
  PUBLIC_LIBS Updraft::base Updraft::model)
