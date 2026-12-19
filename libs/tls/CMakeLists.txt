# Standard C++20 only: the TLS seam (a server context and memory-buffer sessions). Adapters live elsewhere
# (tls_openssl on OpenSSL 3).
updraft_add_library(tls
  SOURCES include/updraft/tls/Tls.h src/Tls.cpp)
