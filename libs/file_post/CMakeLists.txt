# What a person's computer does for file operations by command: leaves files on the fleet server's shelf, locked, and takes what
# machines left there for them. Standard C++20, shared by the console and updraftctl; it blocks, so not for a window's thread.
updraft_add_library(file_post
  SOURCES include/updraft/file_post/FilePost.h src/FilePost.cpp src/PersonShelf.cpp src/PersonShelf.h
  PUBLIC_LIBS Updraft::base Updraft::files
  PRIVATE_LIBS Updraft::fleet_client Updraft::io Updraft::io_curl)
