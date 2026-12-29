# The certificates of a fleet (docs/central-control.md): making requests, issuing, and checking what a trust file says. X.509 comes from
# OpenSSL; the decision what a signature allows is model::Trust's, which knows only plain keys.
find_package(OpenSSL 3 REQUIRED)   # its place was found in libs/tls_openssl
updraft_add_library(certs
  SOURCES include/updraft/certs/Certificate.h src/Certificate.cpp include/updraft/certs/Request.h src/Request.cpp include/updraft/certs/Renewal.h src/Renewal.cpp include/updraft/certs/Issuer.h src/Issuer.cpp include/updraft/certs/EnrolledMachine.h include/updraft/certs/MachineVouch.h src/EnrolledMachine.cpp src/MachineVouch.cpp include/updraft/certs/TrustEditor.h src/TrustEditor.cpp include/updraft/certs/RenewalRound.h src/RenewalRound.cpp include/updraft/certs/ReadOut.h src/ReadOut.cpp include/updraft/certs/HostName.h src/HostName.cpp src/Ossl.h src/Ossl.cpp
  PUBLIC_LIBS Updraft::base Updraft::model
  PRIVATE_LIBS OpenSSL::Crypto OpenSSL::SSL)
target_include_directories(updraft_certs PRIVATE ${PROJECT_SOURCE_DIR}/libs/tls_openssl/src)   # Handles.h
