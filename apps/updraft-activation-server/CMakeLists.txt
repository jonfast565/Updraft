# License activation server for installers that use `Activation` (and the activation tests). Standard C++20 only: the
# executable links no Qt (tests/no_qt_links.cmake checks it).
add_executable(updraft-activation-server main.cpp ActivationServer.cpp ActivationServer.h LicenseBook.cpp LicenseBook.h)
updraft_program_version(updraft-activation-server "Updraft activation server")
target_link_libraries(updraft-activation-server PRIVATE Updraft::base Updraft::model Updraft::keys Updraft::io Updraft::httpserver)
