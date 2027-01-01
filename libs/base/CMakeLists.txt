# Standard C++20 only: no Qt, no third-party types in headers (libsodium, pugixml, utf8proc, PCRE2 and libidn2 stay private). Everything above it may depend on this library.
set(_updraft_idn Updraft::idn2)
if(WIN32)
  set(_updraft_idn "")   # there the system does it (WindowsIcu)
endif()
# What only the operating system can answer: a class for each, built where it belongs (src/system/SystemCalls.h).
set(_posix src/system/PosixCalls.cpp src/system/PosixFiles.cpp src/system/PosixProcesses.cpp src/system/PosixTrust.cpp src/PosixChild.cpp)
if(WIN32)
  set(_system src/system/WindowsCalls.cpp src/system/WindowsFiles.cpp src/system/WindowsProcesses.cpp src/system/WindowsTrust.cpp src/SharedFile.cpp src/WinChild.cpp src/WinSuspender.cpp)
elseif(APPLE)
  set(_system ${_posix} src/system/MacCalls.cpp)
elseif(HAIKU)
  set(_system ${_posix} src/system/HaikuCalls.cpp)
else()
  set(_system ${_posix} src/system/LinuxCalls.cpp)
endif()
updraft_add_library(base STATIC_TWIN
  SOURCES ${_system} src/system/SystemCalls.cpp src/system/PathTrust.cpp src/Text.cpp src/CaseMap.cpp src/TextCase.cpp include/updraft/base/ThreadHandle.h src/ThreadHandle.cpp include/updraft/base/Text.h src/Regex.cpp src/Wildcard.cpp include/updraft/base/Regex.h include/updraft/base/Checked.h src/Grammar.cpp src/Version.cpp src/VersionRange.cpp include/updraft/base/Version.h include/updraft/base/VersionRange.h
          src/BuildVersion.cpp include/updraft/base/BuildVersion.h
          src/Decimal.cpp src/Json.cpp src/Parser.cpp src/Writer.cpp include/updraft/base/Json.h include/updraft/base/JsonParseOptions.h
          src/Fs.cpp include/updraft/base/Place.h src/Place.cpp src/ScratchDir.cpp include/updraft/base/Fs.h include/updraft/base/ScratchDir.h src/Time.cpp include/updraft/base/Time.h
          src/CTime.cpp src/LocalDateTime.cpp src/LocalTime.cpp src/Zone.cpp include/updraft/base/LocalDateTime.h include/updraft/base/LocalTime.h
          src/Crypto.cpp src/Sha256.cpp src/Sha256File.cpp include/updraft/base/Crypto.h include/updraft/base/Sha256.h
          src/Xml.cpp src/XmlElement.cpp include/updraft/base/Xml.h include/updraft/base/XmlElement.h src/Plist.cpp include/updraft/base/Plist.h
          src/Chars.cpp src/Reference.cpp src/RegistryKey.cpp include/updraft/base/RegistryKey.h src/Url.cpp include/updraft/base/Url.h src/HostNameLetters.cpp src/Idn.cpp src/WindowsIcu.cpp include/updraft/base/Idn.h src/Redirect.cpp include/updraft/base/Redirect.h
          src/MappedFile.cpp include/updraft/base/MappedFile.h
          src/TrustedPath.cpp include/updraft/base/TrustedPath.h
          src/ClassicMacPaths.cpp src/PathBuilder.cpp src/PosixPaths.cpp src/RiscOsPaths.cpp src/WindowsPaths.cpp include/updraft/base/PathBuilder.h include/updraft/base/PathStyle.h
          src/AppFolders.cpp src/folders/HaikuFolders.h src/folders/LinuxFolders.cpp src/folders/MacFolders.h src/folders/WindowsFolders.cpp include/updraft/base/AppFolders.h src/AppPaths.cpp include/updraft/base/AppPaths.h
          src/Platform.cpp include/updraft/base/Arch.h include/updraft/base/Os.h include/updraft/base/Platform.h
          src/ConsoleProgress.cpp src/ProgressClock.cpp src/ProgressText.cpp src/ProgressThrottle.cpp include/updraft/base/ConsoleProgress.h include/updraft/base/ProgressClock.h include/updraft/base/ProgressText.h include/updraft/base/ProgressThrottle.h
          src/CommandLine.cpp include/updraft/base/CommandLine.h
          src/LegacyDigest.cpp include/updraft/base/LegacyDigest.h
          src/EnvBlock.cpp src/Environment.cpp src/Process.cpp include/updraft/base/Environment.h include/updraft/base/Process.h src/Elevated.cpp include/updraft/base/Elevated.h
          src/OsVersion.cpp include/updraft/base/OsVersion.h src/SystemStats.cpp include/updraft/base/SystemStats.h
          src/ServiceLog.cpp include/updraft/base/ServiceLog.h
          src/Scm.cpp src/ServiceHost.cpp include/updraft/base/ServiceHost.h
          src/Base32.cpp src/Base64Url.cpp src/BitDigits.cpp src/BitReader.cpp include/updraft/base/Base32.h include/updraft/base/Base64Url.h src/PasswordHash.cpp src/Secret.cpp include/updraft/base/PasswordHash.h include/updraft/base/Secret.h
          src/Totp.cpp include/updraft/base/Totp.h src/SecretPrompt.cpp include/updraft/base/SecretPrompt.h
          src/Origin.cpp include/updraft/base/Origin.h src/FormFields.cpp include/updraft/base/FormFields.h
  PRIVATE_LIBS Updraft::sodium Updraft::pugixml Updraft::utf8proc Updraft::pcre2 ${_updraft_idn} $<$<PLATFORM_ID:Windows>:advapi32> $<$<PLATFORM_ID:Windows>:shell32> "$<$<PLATFORM_ID:Darwin>:-framework IOKit;-framework CoreFoundation>")
set_source_files_properties(src/BuildVersion.cpp PROPERTIES COMPILE_DEFINITIONS UPDRAFT_BUILD_VERSION_TEXT="${PROJECT_VERSION}")   # only this file is compiled again for a new one
