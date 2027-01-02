# The io::HttpClient backend on libcurl, for the Qt-free executables (an io::EventLoop drives it). vcpkg provides curl;
# macOS has it in the SDK.
find_package(CURL REQUIRED)
updraft_add_library(io_curl STATIC_TWIN
  SOURCES include/updraft/io_curl/CurlHttpClient.h src/CurlCall.cpp src/CurlHttpClient.cpp include/updraft/io_curl/OneRequest.h src/OneRequest.cpp src/FileCall.h src/FileCall.cpp
  PUBLIC_LIBS Updraft::io
  PRIVATE_LIBS CURL::libcurl)
