# Pictures without Qt: what the icons of the software catalogue are made from and with.
updraft_add_library(pictures
  SOURCES include/updraft/pictures/Picture.h src/Picture.cpp include/updraft/pictures/IconSheet.h src/IconBitmap.cpp src/IconSheet.cpp src/Reader.cpp include/updraft/pictures/IconFiles.h src/IconFiles.cpp
  PUBLIC_LIBS Updraft::base Updraft::model
  PRIVATE_LIBS Updraft::png)
