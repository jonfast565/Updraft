# Known vulnerabilities from downloaded OSV records (https://ossf.github.io/osv-schema/), turned into compliance rules.
# Nothing here uses the network. Standard C++20 only.
updraft_add_library(osv
  SOURCES include/updraft/osv/Record.h include/updraft/osv/Exposure.h include/updraft/osv/VulnRule.h src/Reader.cpp src/Record.cpp src/Exposure.cpp src/VulnRule.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet)
