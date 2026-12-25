The unpacking half of zlib 1.3.2 (https://zlib.net), from the copy in Qt 6.11's sources with Qt's own changes (its `qtpatches.diff`) taken back out.
Only the clients for old systems use it, for packages compressed with gzip (`cmake/LegacyCore.cmake`). The main build links the system's or vcpkg's zlib.
