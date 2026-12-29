# Build-time helper: writes the help (help/) as pages for an Apple Help Book, and as the project of a .chm.
add_executable(updraft-helpbook HelpBookWriter.cpp HelpBookWriter.h main.cpp)
target_link_libraries(updraft-helpbook PRIVATE Updraft::help_book Updraft::help)
