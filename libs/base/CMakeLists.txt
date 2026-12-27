# Standard C++20 only: no Qt, no third-party types in headers (libsodium, pugixml, utf8proc, PCRE2 and libidn2 stay private). Everything above it may depend on this library.
updraft_add_library(base STATIC_TWIN
  SOURCES src/Text.cpp src/TextCase.cpp include/updraft/base/Text.h src/Regex.cpp include/updraft/base/Regex.h include/updraft/base/Checked.h src/Version.cpp include/updraft/base/Version.h
          src/BuildVersion.cpp include/updraft/base/BuildVersion.h
          src/Json.cpp include/updraft/base/Json.h
          src/Fs.cpp include/updraft/base/Fs.h src/Time.cpp include/updraft/base/Time.h
          src/LocalTime.cpp include/updraft/base/LocalTime.h
          src/Crypto.cpp include/updraft/base/Crypto.h
          src/Xml.cpp include/updraft/base/Xml.h src/Plist.cpp include/updraft/base/Plist.h
          src/Url.cpp include/updraft/base/Url.h src/Idn.cpp include/updraft/base/Idn.h src/Redirect.cpp include/updraft/base/Redirect.h
          src/MappedFile.cpp include/updraft/base/MappedFile.h
          src/TrustedPath.cpp include/updraft/base/TrustedPath.h
          src/AppPaths.cpp include/updraft/base/AppPaths.h
          src/Platform.cpp include/updraft/base/Platform.h
          src/Progress.cpp include/updraft/base/Progress.h
          src/CommandLine.cpp include/updraft/base/CommandLine.h
          src/LegacyDigest.cpp include/updraft/base/LegacyDigest.h
          src/Process.cpp include/updraft/base/Process.h src/Elevated.cpp include/updraft/base/Elevated.h
          src/OsVersion.cpp include/updraft/base/OsVersion.h src/SystemStats.cpp include/updraft/base/SystemStats.h
          src/ServiceLog.cpp include/updraft/base/ServiceLog.h
          src/ServiceHost.cpp include/updraft/base/ServiceHost.h
          src/TextCodec.cpp include/updraft/base/TextCodec.h src/Secret.cpp include/updraft/base/Secret.h
          src/Totp.cpp include/updraft/base/Totp.h src/SecretPrompt.cpp include/updraft/base/SecretPrompt.h
          src/Origin.cpp include/updraft/base/Origin.h src/FormFields.cpp include/updraft/base/FormFields.h
  PRIVATE_LIBS Updraft::sodium Updraft::pugixml Updraft::utf8proc Updraft::pcre2 Updraft::idn2 $<$<PLATFORM_ID:Windows>:advapi32> $<$<PLATFORM_ID:Windows>:shell32> "$<$<PLATFORM_ID:Darwin>:-framework IOKit;-framework CoreFoundation>")
set_source_files_properties(src/BuildVersion.cpp PROPERTIES COMPILE_DEFINITIONS UPDRAFT_BUILD_VERSION_TEXT="${PROJECT_VERSION}")   # only this file is compiled again for a new one
