updraft_add_library(publish
  SOURCES include/updraft/publish/ManifestBuilder.h include/updraft/publish/PolicyEditor.h include/updraft/publish/GitHubPublisher.h include/updraft/publish/PlanStore.h include/updraft/publish/RingSigner.h include/updraft/publish/AutoDelta.h
          src/ManifestBuilder.cpp src/PolicyEditor.cpp src/GitHubPublisher.cpp src/PlanStore.cpp src/RingSigner.cpp src/AutoDelta.cpp include/updraft/publish/ReleaseJoin.h src/ReleaseJoin.cpp include/updraft/publish/ServerPublisher.h src/ServerPublisher.cpp include/updraft/publish/ReleaseFolder.h src/ReleaseFolder.cpp include/updraft/publish/PolicyPublisher.h src/PolicyPublisher.cpp include/updraft/publish/PolicyChanges.h src/PolicyChanges.cpp include/updraft/publish/CatalogEditor.h src/CatalogEditor.cpp include/updraft/publish/CatalogChanges.h src/CatalogChanges.cpp
  PUBLIC_LIBS Updraft::base Updraft::model Updraft::package Updraft::github Updraft::fleet Updraft::rollout
  PRIVATE_LIBS Updraft::io Updraft::io_curl)
