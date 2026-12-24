The unpacking half of zlib 1.3.2 (https://zlib.net), unchanged but for Qt's two lines about symbol visibility: it is the copy in Qt 6.11's sources.
Only the clients for old systems use it, for packages compressed with gzip (`cmake/LiteCore.cmake`). The main build links the system's or vcpkg's zlib.
