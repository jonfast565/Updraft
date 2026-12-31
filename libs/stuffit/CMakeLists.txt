# Reads and writes StuffIt archives, the packages of old Macs, with the character sets of their names. Standard C++20 without
# std::filesystem: the clients for old systems compile it (cmake/LegacyCore.cmake). Namespace updraft::legacy.
updraft_add_library(stuffit
  SOURCES src/Charset.cpp include/updraft/stuffit/Charset.h
          src/StuffIt.cpp src/Unpacker.cpp include/updraft/stuffit/StuffIt.h src/StuffItWriter.cpp include/updraft/stuffit/StuffItWriter.h src/stuffit/Archive.cpp src/stuffit/ClassicArchive.cpp src/stuffit/StuffIt5Archive.cpp src/stuffit/Archive.h src/stuffit/PackedFile.h src/stuffit/ForkWriter.cpp src/stuffit/PackedFork.cpp src/stuffit/ForkWriter.h src/stuffit/PackedFork.h
          src/stuffit/PrefixCode.cpp src/stuffit/PrefixCode.h src/stuffit/Arsenic.h src/stuffit/Huffman.h src/stuffit/Lzw.h src/stuffit/Method13.h src/stuffit/Rle90.h src/stuffit/Stored.h src/stuffit/Huffman.cpp src/stuffit/HuffmanTree.cpp src/stuffit/Lzw.cpp src/stuffit/LzwWords.cpp src/stuffit/Rle90.cpp src/stuffit/Stored.cpp src/stuffit/CodeReader.cpp src/stuffit/Method13.cpp
          src/stuffit/Method13Tables.h src/stuffit/ArithmeticDecoder.cpp src/stuffit/Arsenic.cpp src/stuffit/BlockReader.cpp src/stuffit/Model.cpp src/stuffit/Runs.cpp src/stuffit/Unsorted.cpp
          include/updraft/stuffit/Stream.h
  PUBLIC_LIBS Updraft::base)
