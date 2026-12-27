# What a terminal shows: the output of a program turned into cells, and keys into what the program expects. Standard C++
# around libvterm; the console draws it.
updraft_add_library(terminal_screen SOURCES include/updraft/terminal_screen/Cell.h include/updraft/terminal_screen/Colour.h include/updraft/terminal_screen/Key.h include/updraft/terminal_screen/Modifiers.h include/updraft/terminal_screen/Screen.h src/Guard.h src/Guard.cpp src/Screen.cpp PUBLIC_LIBS Updraft::base PRIVATE_LIBS Updraft::vterm)
