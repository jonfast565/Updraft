updraft_add_library(github
  SOURCES include/updraft/github/GitHubClient.h include/updraft/github/Release.h
          include/updraft/github/ReleaseSource.h src/ReleaseSource.cpp include/updraft/github/StaticLayout.h src/StaticLayout.cpp
          src/GitHubClient.cpp src/HttpGet.cpp src/HttpGet.h
  PUBLIC_LIBS Updraft::core Qt6::Core Qt6::Network
  PRIVATE_LIBS Updraft::io_qt)
