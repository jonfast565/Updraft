# Files of a machine: what may be touched, the operations on them with their queue, and both ends of the encrypted session of the
# console's file browser. Standard C++20. All but the queue with its threads is the old clients', too (cmake/LegacyCore.cmake).
if(WIN32)
  set(_system src/system/WindowsDisk.cpp src/system/WindowsSource.cpp)
else()
  set(_system src/system/PosixDisk.cpp src/system/PosixSink.cpp src/system/PosixSource.cpp)
  if(APPLE)
    list(APPEND _system src/system/MacDisk.cpp)
  elseif(HAIKU)
    list(APPEND _system src/system/HaikuDisk.cpp)
  else()
    list(APPEND _system src/system/LinuxDisk.cpp)
  endif()
endif()
updraft_add_library(files
  SOURCES ${_system} include/updraft/files/CodeWords.h include/updraft/files/Courier.h include/updraft/files/Exchange.h include/updraft/files/Flow.h include/updraft/files/HostTalk.h include/updraft/files/Latch.h include/updraft/files/Listed.h include/updraft/files/Messages.h include/updraft/files/OperationDesk.h include/updraft/files/Wire.h include/updraft/files/Disk.h include/updraft/files/Entry.h include/updraft/files/Facts.h include/updraft/files/FileBook.h include/updraft/files/FileQueue.h include/updraft/files/FileTurn.h include/updraft/files/Item.h include/updraft/files/Names.h include/updraft/files/Operation.h include/updraft/files/Parcel.h include/updraft/files/ParcelIn.h include/updraft/files/ParcelOut.h include/updraft/files/Shelf.h include/updraft/files/Piece.h include/updraft/files/Places.h include/updraft/files/Progress.h include/updraft/files/Reach.h include/updraft/files/Task.h
          src/CodeWords.cpp src/FileBook.cpp src/FileQueue.cpp src/FileTurn.cpp src/Decode.cpp src/Encode.cpp src/Exchange.cpp src/Flow.cpp src/HostTalk.cpp src/Listed.cpp src/Wire.cpp src/Filling.cpp src/Item.cpp src/Names.cpp src/Operation.cpp src/Parcel.cpp src/ParcelIn.cpp src/ParcelOut.cpp src/Places.cpp src/Reach.cpp src/Task.cpp src/DiskPages.h src/DiskPages.cpp include/updraft/files/Look.h src/NameSearch.h src/NameSearch.cpp src/TreeWalk.cpp src/tasks/CopyTask.cpp src/tasks/DeleteTask.cpp src/tasks/GetTask.cpp src/tasks/OneStepTask.cpp src/tasks/SendTask.cpp
  PUBLIC_LIBS Updraft::base Updraft::sealed)
