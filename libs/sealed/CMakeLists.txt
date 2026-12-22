# The end-to-end encrypted channel between a console and a machine, and what carries it. Shared by screen sharing and
# terminals; the agent links it, so nothing here may need a desktop.
updraft_add_library(sealed SOURCES include/updraft/sealed/Bytes.h include/updraft/sealed/Channel.h include/updraft/sealed/Link.h include/updraft/sealed/SealedBox.h include/updraft/sealed/SecretBox.h src/SealedBox.cpp src/SecretBox.cpp src/Channel.cpp src/Link.cpp
                    PUBLIC_LIBS Updraft::base PRIVATE_LIBS Updraft::sodium)
