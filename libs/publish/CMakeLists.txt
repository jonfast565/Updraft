updraft_add_library(publish
  SOURCES include/updraft/publish/ManifestBuilder.h include/updraft/publish/PolicyEditor.h include/updraft/publish/GitHubPublisher.h include/updraft/publish/SigningKey.h
          src/ManifestBuilder.cpp src/PolicyEditor.cpp src/GitHubPublisher.cpp src/SigningKey.cpp
  PUBLIC_LIBS Updraft::core Updraft::model Updraft::package Updraft::github Updraft::io Qt6::Network Qt6::Core
  PRIVATE_LIBS Updraft::io_qt)
