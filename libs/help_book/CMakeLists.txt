# The help as books for the systems' own viewers: pages of an Apple Help Book, the project of a .chm for Windows, and that of a .hlp for older ones. Part of the build
# (apps/updraft-helpbook), never of a program. Only where md4c is, which reads the Markdown: that is the Mac that releases are made on.
updraft_add_library(help_book
  SOURCES include/updraft/help_book/ChmProject.h include/updraft/help_book/HelpPage.h include/updraft/help_book/WebBook.h include/updraft/help_book/WinHelpProject.h
          src/ChmProject.cpp src/HelpPage.cpp src/WebBook.cpp src/RtfWriter.cpp src/RtfWriter.h src/WinHelpProject.cpp
  PUBLIC_LIBS Updraft::help
  PRIVATE_LIBS Updraft::base md4c::md4c-html)
