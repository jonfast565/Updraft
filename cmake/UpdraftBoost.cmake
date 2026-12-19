# Provides Updraft::boost_headers: Boost's header-only libraries (Beast's HTTP parser for libs/httpserver).
# vcpkg (boost-beast) and Homebrew both install Boost's CMake config, which exports Boost::headers.
if(TARGET Updraft::boost_headers)
  return()
endif()

find_package(Boost 1.83 CONFIG REQUIRED)
add_library(updraft_boost_headers INTERFACE)
target_link_libraries(updraft_boost_headers INTERFACE Boost::headers)
# Beast and Asio header-only, without the parts we do not use
target_compile_definitions(updraft_boost_headers INTERFACE BOOST_ASIO_NO_DEPRECATED BOOST_BEAST_USE_STD_STRING_VIEW)
add_library(Updraft::boost_headers ALIAS updraft_boost_headers)
