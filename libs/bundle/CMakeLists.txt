# Files a machine's owner lets a signed collect command ask for: packed and sealed on the machine, checked and opened by the
# console and updraftctl. Standard C++20 only.
updraft_add_library(bundle
  SOURCES include/updraft/bundle/OwnFile.h include/updraft/bundle/BundleMaker.h include/updraft/bundle/BundleReader.h include/updraft/bundle/BundlePack.h src/OwnFile.cpp src/BundleMaker.cpp src/BundlePack.cpp src/BundleReader.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::model
  PRIVATE_LIBS Updraft::package)
