# License activation server for installers that use `Activation` (and the activation tests).
add_executable(updraft-activation-server main.cpp ActivationServer.cpp ActivationServer.h)
target_link_libraries(updraft-activation-server PRIVATE Updraft::core Updraft::httpserver Qt6::Core Qt6::Network)
