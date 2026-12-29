# The help every program shows: contents and articles (help/ in the source), read, checked and searched. Standard C++ only; the window is help_ui's,
# and what the systems' own viewers get is written by apps/updraft-helpbook.
updraft_add_library(help
  SOURCES include/updraft/help/HelpBook.h include/updraft/help/HelpHit.h include/updraft/help/HelpLinks.h include/updraft/help/HelpPages.h include/updraft/help/HelpSearch.h
          include/updraft/help/HelpTopic.h src/HelpBook.cpp src/HelpLinks.cpp src/HelpPages.cpp src/HelpSearch.cpp
  PRIVATE_LIBS Updraft::base)
