# A shell on a machine for the console's Terminal window: the pseudoterminal and both ends of its encrypted session.
# Standard C++20. The agent links it, so nothing here may need a desktop; what carries it is a sealed::Link.
set(_pty src/Child.cpp src/PosixPty.cpp src/PtyPosix.cpp)
if(WIN32)
  set(_pty src/Api.cpp src/PtyWindows.cpp src/WindowsPty.cpp)
endif()
updraft_add_library(terminal
  SOURCES include/updraft/terminal/Pty.h include/updraft/terminal/Shell.h include/updraft/terminal/Messages.h include/updraft/terminal/Wire.h include/updraft/terminal/HostSession.h include/updraft/terminal/ViewerSession.h
          src/Decode.cpp src/Wire.cpp src/HostSession.cpp src/ViewerSession.cpp ${_pty}
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::session)
