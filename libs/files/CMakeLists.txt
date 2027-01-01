# Files of a machine: what may be touched, the operations on them with their queue, and both ends of the encrypted session of the
# console's file browser. Standard C++20. All but the queue with its threads is the old clients', too (cmake/LegacyCore.cmake).
if(WIN32)
  set(_system src/system/WindowsDisk.cpp)
else()
  set(_system src/system/PosixDisk.cpp)
endif()
updraft_add_library(files
  SOURCES ${_system} include/updraft/files/Courier.h include/updraft/files/Disk.h include/updraft/files/Entry.h include/updraft/files/FileBook.h include/updraft/files/FileQueue.h include/updraft/files/FileTurn.h include/updraft/files/Item.h include/updraft/files/Names.h include/updraft/files/Operation.h include/updraft/files/Piece.h include/updraft/files/Progress.h include/updraft/files/Reach.h include/updraft/files/Task.h
          src/FileBook.cpp src/FileQueue.cpp src/FileTurn.cpp src/Filling.cpp src/Item.cpp src/Names.cpp src/Operation.cpp src/Reach.cpp src/Task.cpp src/TreeWalk.cpp src/tasks/CopyTask.cpp src/tasks/DeleteTask.cpp src/tasks/GetTask.cpp src/tasks/OneStepTask.cpp src/tasks/SendTask.cpp
  PUBLIC_LIBS Updraft::base)
