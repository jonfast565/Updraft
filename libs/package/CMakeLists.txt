updraft_add_library(package STATIC_TWIN
  SOURCES include/updraft/package/Zstd.h include/updraft/package/Gzip.h include/updraft/package/Tar.h include/updraft/package/Package.h include/updraft/package/Sfx.h include/updraft/package/Delta.h include/updraft/package/PackageSignature.h
          src/Zstd.cpp src/Gzip.cpp src/Gunzip.cpp src/EntryPath.cpp src/Tar.cpp src/Package.cpp src/Sfx.cpp src/Delta.cpp src/PackageSignature.cpp
  PUBLIC_LIBS Updraft::base Updraft::model
  PRIVATE_LIBS Updraft::zstd Updraft::zlib)
