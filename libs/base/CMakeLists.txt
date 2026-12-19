# Standard C++20 only: no Qt, no third-party types in headers (libsodium stays private). Everything above it may depend on this library.
updraft_add_library(base STATIC_TWIN
  SOURCES src/Text.cpp include/updraft/base/Text.h src/Version.cpp include/updraft/base/Version.h
          src/Json.cpp include/updraft/base/Json.h
          src/Fs.cpp include/updraft/base/Fs.h src/Time.cpp include/updraft/base/Time.h
          src/LocalTime.cpp include/updraft/base/LocalTime.h
          src/Crypto.cpp include/updraft/base/Crypto.h
          src/XmlWriter.cpp include/updraft/base/XmlWriter.h
          src/Url.cpp include/updraft/base/Url.h src/Redirect.cpp include/updraft/base/Redirect.h
          src/MappedFile.cpp include/updraft/base/MappedFile.h
          src/TrustedPath.cpp include/updraft/base/TrustedPath.h
          src/AppPaths.cpp include/updraft/base/AppPaths.h
          src/Platform.cpp include/updraft/base/Platform.h
          src/Progress.cpp include/updraft/base/Progress.h
          src/CommandLine.cpp include/updraft/base/CommandLine.h
          src/LegacyDigest.cpp include/updraft/base/LegacyDigest.h
          src/Process.cpp include/updraft/base/Process.h
  PRIVATE_LIBS Updraft::sodium $<$<PLATFORM_ID:Windows>:advapi32> "$<$<PLATFORM_ID:Darwin>:-framework IOKit;-framework CoreFoundation>")
