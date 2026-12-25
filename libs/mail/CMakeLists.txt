# Sends mail through a mail server the owner names: SMTP from libcurl, apart from io_curl, whose client speaks http and https only.
find_package(CURL REQUIRED)
updraft_add_library(mail
  SOURCES include/updraft/mail/Message.h src/Message.cpp include/updraft/mail/Smtp.h src/Smtp.cpp
  PUBLIC_LIBS Updraft::base Updraft::model
  PRIVATE_LIBS Updraft::io_curl CURL::libcurl)
