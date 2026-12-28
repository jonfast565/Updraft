updraft_add_library(github
  SOURCES include/updraft/github/GitHubApi.h include/updraft/github/GitHubClient.h include/updraft/github/GitHubConfig.h include/updraft/github/FetchedFile.h include/updraft/github/RateLimit.h include/updraft/github/Release.h include/updraft/github/ReleaseAsset.h include/updraft/github/RepoRef.h
          include/updraft/github/ReleaseSource.h src/HttpSource.cpp src/ReleaseSource.cpp include/updraft/github/StaticLayout.h src/StaticLayout.cpp
          src/GitHubApi.cpp src/GitHubClient.cpp src/Release.cpp src/ReleaseDocuments.cpp include/updraft/github/ReleaseDocuments.h src/RepoRef.cpp src/Get.cpp src/HttpGet.cpp src/HttpResult.cpp src/HttpGet.h src/HttpResult.h
  PUBLIC_LIBS Updraft::base Updraft::io)
