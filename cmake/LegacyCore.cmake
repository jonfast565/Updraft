# updraft_legacy_core: everything the small client shares with Updraft (libs/legacy, libs/model and part of libs/base), with
# libsodium, utf8proc, Mbed TLS and zlib, as one static library for an old system's cross-compiler. Included by the clients' own small
# projects (apps/updraft9x, apps/updraft-macos9, apps/updraft-macosx); the main build does not use it.
include_guard(GLOBAL)
include(FetchContent)
get_filename_component(UPDRAFT_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# An archive already in build/dl is used as it is; its hash is checked either way.
function(updraft_old_source name file sha256 url)
  if(EXISTS "${UPDRAFT_ROOT}/build/dl/${file}")
    set(url "file://${UPDRAFT_ROOT}/build/dl/${file}")
  endif()
  FetchContent_Declare(${name} URL "${url}" URL_HASH SHA256=${sha256} SOURCE_SUBDIR no-cmake-here)
  FetchContent_MakeAvailable(${name})
  set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()
updraft_old_source(sodium libsodium-1.0.22.tar.gz adbdd8f16149e81ac6078a03aca6fc03b592b89ef7b5ed83841c086191be3349
                   https://download.libsodium.org/libsodium/releases/libsodium-1.0.22.tar.gz)
updraft_old_source(utf8proc utf8proc-2.12.0.tar.gz f564011d38b2888d583d510b08e69ffa15aa117155db1b9b49ef1dfe1fa25111
                   https://github.com/JuliaStrings/utf8proc/archive/refs/tags/v2.12.0.tar.gz)
updraft_old_source(mbedtls mbedtls-3.6.8.tar.bz2 bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
                   https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2)

set(_gen "${CMAKE_CURRENT_BINARY_DIR}/legacy-include")

# The part of libsodium without processor-specific code. RANDOMBYTES_*: no random source is built in (libs/legacy/cross/NoRandom.h).
set(_sodium "${sodium_SOURCE_DIR}/src/libsodium")
set(VERSION 1.0.22)
set(SODIUM_LIBRARY_VERSION_MAJOR 26)
set(SODIUM_LIBRARY_VERSION_MINOR 4)
configure_file("${_sodium}/include/sodium/version.h.in" "${_sodium}/include/sodium/version.h" @ONLY)   # it includes its neighbours
file(GLOB_RECURSE _sodium_files "${_sodium}/*.c")
list(FILTER _sodium_files EXCLUDE REGEX "avx|sse|aesni|armcrypto|neon|sysrandom|randombytes_internal")
add_library(legacy_sodium STATIC ${_sodium_files})
# CMake finds no byte order in a 68K Mac's program. A wrong one gives wrong ciphers, which only the other end notices.
include(CheckCSourceCompiles)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
check_c_source_compiles("#if __BYTE_ORDER__ != __ORDER_BIG_ENDIAN__\n#error little\n#endif\nint big;" UPDRAFT_BIG_ENDIAN)
unset(CMAKE_TRY_COMPILE_TARGET_TYPE)
target_include_directories(legacy_sodium PUBLIC "${_sodium}/include" PRIVATE "${_sodium}/include/sodium")
target_compile_definitions(legacy_sodium PUBLIC SODIUM_STATIC
  PRIVATE CONFIGURED=1 DEV_MODE=0 RANDOMBYTES_CUSTOM_IMPLEMENTATION RANDOMBYTES_DEFAULT_IMPLEMENTATION=NULL
          $<IF:$<BOOL:${UPDRAFT_BIG_ENDIAN}>,NATIVE_BIG_ENDIAN=1,NATIVE_LITTLE_ENDIAN=1>)

# A 68000 multiplies 16 bits by 16, and signatures are made of numbers of 256 bits: these make them several times faster (docs/old-systems.md).
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
check_c_source_compiles("#ifndef __m68k__\n#error another\n#endif\nint m68k;" UPDRAFT_M68K)
unset(CMAKE_TRY_COMPILE_TARGET_TYPE)
if(UPDRAFT_M68K)
  enable_language(ASM)
  set(_m68k "${UPDRAFT_ROOT}/libs/legacy/cross/m68k")
  target_sources(legacy_sodium PRIVATE "${_m68k}/field.c" "${_m68k}/field16.S" "${_m68k}/multiply.S")
  target_include_directories(legacy_sodium BEFORE PRIVATE "${_m68k}")
endif()

add_library(legacy_utf8proc STATIC "${utf8proc_SOURCE_DIR}/utf8proc.c")
target_include_directories(legacy_utf8proc PUBLIC "${utf8proc_SOURCE_DIR}")
target_compile_definitions(legacy_utf8proc PUBLIC UTF8PROC_STATIC)

# https for systems without it, or with one too old (libs/legacy/cross/Tls.h). Only what mbedtls_legacy.h asks for is compiled in.
file(GLOB _mbedtls_files "${mbedtls_SOURCE_DIR}/library/*.c")
list(FILTER _mbedtls_files EXCLUDE REGEX "/(psa_|net_sockets|entropy|timing|ssl_tls13|padlock|aesni|aesce)[^/]*$")
add_library(legacy_mbedtls STATIC ${_mbedtls_files})
target_include_directories(legacy_mbedtls PUBLIC "${mbedtls_SOURCE_DIR}/include" PRIVATE "${mbedtls_SOURCE_DIR}/library")
target_include_directories(legacy_mbedtls PUBLIC "${UPDRAFT_ROOT}/libs/legacy/cross")
target_compile_definitions(legacy_mbedtls PUBLIC "MBEDTLS_CONFIG_FILE=\"mbedtls_legacy.h\"")

# The authorities whose certificates that https accepts: a file beside each client, which can be replaced when it is old.
find_file(UPDRAFT_ROOTS NAMES cert.pem ca-certificates.crt PATHS /opt/homebrew/etc/ca-certificates /usr/local/etc/ca-certificates /etc/ssl/certs /etc/ssl NO_CMAKE_FIND_ROOT_PATH NO_DEFAULT_PATH
          DOC "PEM file of the authorities the old clients trust for https (Mozilla's list)")
if(NOT UPDRAFT_ROOTS)
  message(FATAL_ERROR "Name a PEM file of certificate authorities with -DUPDRAFT_ROOTS=...")
endif()
function(updraft_old_roots target folder)
  add_custom_command(TARGET ${target} POST_BUILD VERBATIM COMMAND ${CMAKE_COMMAND} -E copy_if_different "${UPDRAFT_ROOTS}" "${folder}/roots.pem")
endfunction()

# The export headers the main build generates; nothing is exported here.
foreach(_lib IN ITEMS base model fleet day_rules script_text rule_lang stuffit package bundle legacy uds_lang uds_runtime sealed desk live settings discover files sound)
  string(TOUPPER ${_lib} _upper)
  file(WRITE "${_gen}/updraft/${_lib}/Export.h.in" "#pragma once\n#define UPDRAFT_${_upper}_EXPORT\n#define UPDRAFT_${_upper}_NO_EXPORT\n")
  configure_file("${_gen}/updraft/${_lib}/Export.h.in" "${_gen}/updraft/${_lib}/Export.h" COPYONLY)
endforeach()

add_library(legacy_zlib STATIC "${UPDRAFT_ROOT}/libs/legacy/cross/zlib/adler32.c" "${UPDRAFT_ROOT}/libs/legacy/cross/zlib/crc32.c" "${UPDRAFT_ROOT}/libs/legacy/cross/zlib/inffast.c"
  "${UPDRAFT_ROOT}/libs/legacy/cross/zlib/inflate.c" "${UPDRAFT_ROOT}/libs/legacy/cross/zlib/inftrees.c" "${UPDRAFT_ROOT}/libs/legacy/cross/zlib/zutil.c")
target_include_directories(legacy_zlib PUBLIC "${UPDRAFT_ROOT}/libs/legacy/cross/zlib")
target_compile_definitions(legacy_zlib PUBLIC Z_SOLO)   # no memory functions or files of its own

set(_core "")
foreach(_f IN ITEMS Decimal Json Parser Writer Grammar Version VersionRange BuildVersion Text CaseMap TextCase Base32 Base64Url BitDigits BitReader Time CTime LocalDateTime LocalTime Zone Chars Reference Url RegistryKey Redirect Crypto Sha256 Sha256File ClassicMacPaths PathBuilder PosixPaths RiscOsPaths WindowsPaths)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/base/src/${_f}.cpp")
endforeach()
foreach(_f IN ITEMS AcceptedSerials BootMark AccountReport AssignedRecord AssignedSoftware Catalog CatalogReader CatalogText Grant GrantNumbers CatalogKeeper EnrollCode InstallGate InstallPermit Clock InstallSchedule MaintenanceWindow MachineKey MachineProof MachineName ComputerDetails DiskReport FleetAdvice HelpRequest HelpState SettingsFile SettingsKeeper Check InstallerSpec Manifest PackageParser PackagePolicy Policy ProductParser ResolveContext PolicyTarget Rollout RootChain SealedLetter SealedFiles SealedOutput LineProof SealedPost SettingsSchema KeyFingerprint Signature Signatures ApproverLabel SoftwareIcon SoftwareOffer GoingBack StepBack Trust Account AccountCertificate Right TrustFile TrustFileReader UndoRule SystemItem SystemItems SystemRecord SystemState SystemKeeper ReportTables SystemReport SystemWords HomeFleet)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/model/src/${_f}.cpp")
endforeach()
include("${UPDRAFT_ROOT}/cmake/UpdraftHome.cmake")
set_source_files_properties("${UPDRAFT_ROOT}/libs/model/src/HomeFleet.cpp" PROPERTIES COMPILE_DEFINITIONS
  "UPDRAFT_HOME_REPOSITORY_TEXT=\"${UPDRAFT_HOME_REPOSITORY}\";UPDRAFT_HOME_BRANCH_TEXT=\"${UPDRAFT_HOME_BRANCH}\";UPDRAFT_HOME_ROOT_TEXT=\"${UPDRAFT_HOME_ROOT}\"")
# Where the fleet server is, when it has moved.
foreach(_f IN ITEMS Answer FleetPapers FoundPlace Place Question)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/discover/src/${_f}.cpp")
endforeach()
# How commands are read and checked: the agent's own code.
foreach(_f IN ITEMS Abilities RestartPlan AccountChange Collect Command CommandCodec CommandField CommandJson Fetch FetchReader FileJob FileJobBook BuildFolder QueueRecord SealedFileJob MachineLetter JobControl Script ScriptCheck ScriptReader CommandDoor CommandEnvelope CommandSigner CommandVerifier SentCommand SerialsJson VerifiedCommand DeskEnding DesktopGrant FilesGrant ManageGrant RelayTicket SessionGrant SessionProof TerminalGrant KeyCombo Keys Macro MacroReader MacroStep BootPlaceholders ExampleNames GuestTools Netboot ProfileCheck ProfileReader ProfilesFile SealedScript ApprovedBy Approver Rights ScheduledTask TaskBook TaskJson TaskRun TaskSchedule TaskScheduleReader Written UserMessage Words EntryCheck EntryReader PoolSettings Vms Wake)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/fleet/src/${_f}.cpp")
endforeach()
# File operations of a command, as every agent reads them.
foreach(_f IN ITEMS CodeWords Decode DiskPages Encode Exchange FileBook FileTurn Filling Flow HostTalk Item Listed NameSearch Names Operation Parcel ParcelIn ParcelOut Places Reach Task TreeWalk Wire tasks/CopyTask tasks/DeleteTask tasks/GetTask tasks/OneStepTask tasks/SendTask)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/files/src/${_f}.cpp")
endforeach()
foreach(_f IN ITEMS DayRule MonthDays DayRuleParser RuleTimes)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/day_rules/src/${_f}.cpp")
endforeach()
foreach(_f IN ITEMS Def ScriptLanguages)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/script_text/src/${_f}.cpp")
endforeach()
foreach(_f IN ITEMS Packages)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/rule_lang/src/${_f}.cpp")
endforeach()
foreach(_f IN ITEMS Charset StuffIt Unpacker stuffit/Archive stuffit/ClassicArchive stuffit/StuffIt5Archive stuffit/ForkWriter stuffit/PackedFork stuffit/PrefixCode stuffit/Huffman stuffit/HuffmanTree stuffit/Lzw stuffit/LzwWords stuffit/Rle90 stuffit/Stored stuffit/CodeReader stuffit/Method13 stuffit/ArithmeticDecoder stuffit/Arsenic stuffit/BlockReader stuffit/Model stuffit/Runs stuffit/Unsorted)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/stuffit/src/${_f}.cpp")
endforeach()
list(APPEND _core "${UPDRAFT_ROOT}/libs/bundle/src/BundlePack.cpp")
foreach(_f IN ITEMS FarScreen ScreenCall ScreenServer SessionCommand DiskNames PostShelf DeskWire KeptLine link/LinkMessages link/Requests link/StandingLine FileOrders FilesDesk FileLine FileRows Questions FileWork KeptFile OldDisk OwnInstaller Paths Address Entry Proxy ProxySettings RandomPool Download Host Blocks Files Config Reader Attempt CommandsReader MemberReader MessagesReader ProductReader SelfServiceReader SoftwareReader State StateFile Watch Keeper KeeperMark Commands Collector StoredZstd Desk DeskLink DeskSession ScreenTiles WholeClicks Membership ServerSearch JoinByCode CentralSettings Release Catalogue Arguments Engine engine/AboutPage engine/BesideChange engine/Choices engine/ChosenSoftware engine/ClientEngine engine/Common engine/Fetcher engine/HelpDesk engine/Installs engine/MsiChange engine/OfferFinder engine/Orders engine/OwnChange engine/OwnComputer engine/OwnProduct engine/PolicyCheck engine/Record engine/Reports engine/Restarts engine/SoftwareRemoval engine/StatusWords engine/SystemCare FileSettings RegistrySettings ServiceSettings SystemSettings Ace NtRights SoftwareIcons Cli OwnFile SettingsBook MacBinary RiscOsFileType PackManFiles IniReader View Shelf Contents HelpText Programs Running Bars Progress ProgressFile Payload)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/legacy/src/${_f}.cpp")
endforeach()
foreach(_f IN ITEMS RegValue Registry setup/InstallLog setup/Leftovers setup/Setup setup/Ground setup/Trail setup/Journal setup/PackageFile setup/Script setup/script/FileChanges setup/script/FileCommands setup/script/FlowCommands setup/script/ProgramCommands setup/script/RegistryChanges setup/script/RegistryCommands setup/script/ScriptCheck setup/script/ScriptCommands setup/script/ScriptState setup/script/SystemCommands setup/script/TextCommands InstallerBox JoinFile setup/ClientFolder setup/MsiSteps setup/Installation setup/Removal setup/SetupWork)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/legacy/src/${_f}.cpp")
endforeach()
# The settings as a window shows and changes them: the agent's own code, without what only its settings need.
foreach(_f IN ITEMS LocalSettings ProxyAddress OwnSettings SettingsEdit Numeric SettingCheck SettingDrafts SettingEditor SettingRows BootRules Make PoolForm ProxmoxRules SettingPart SettingShape SystemForms VmRules Words SettingWords)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/settings/src/${_f}.cpp")
endforeach()
# A desktop session: its sealed messages, what travels in them, and the pictures.
list(APPEND _core "${UPDRAFT_ROOT}/libs/sealed/src/Handshake.cpp" "${UPDRAFT_ROOT}/libs/sealed/src/SecureChannel.cpp" "${UPDRAFT_ROOT}/libs/live/src/Parcel.cpp" "${UPDRAFT_ROOT}/libs/live/src/ParcelReader.cpp")
foreach(_f IN ITEMS Arrow HeldInput InputEvent Picture Rect SessionStates KeyMap RunTiles Decode Encode Reader Trail Wire Writer)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/desk/src/${_f}.cpp")
endforeach()
# What Updraft packages are read with: the parts of those libraries that need no std::filesystem.
list(APPEND _core "${UPDRAFT_ROOT}/libs/package/src/TarFormat.cpp" "${UPDRAFT_ROOT}/libs/package/src/TarReader.cpp" "${UPDRAFT_ROOT}/libs/package/src/TarWriter.cpp" "${UPDRAFT_ROOT}/libs/package/src/GzipDecompressor.cpp" "${UPDRAFT_ROOT}/libs/package/src/EntryPath.cpp"
     "${UPDRAFT_ROOT}/libs/uds_lang/src/Instr.cpp" "${UPDRAFT_ROOT}/libs/uds_lang/src/Program.cpp" "${UPDRAFT_ROOT}/libs/uds_lang/src/ProgramJson.cpp" "${UPDRAFT_ROOT}/libs/uds_lang/src/CommandLine.cpp" "${UPDRAFT_ROOT}/libs/uds_lang/src/Strings.cpp" "${UPDRAFT_ROOT}/libs/uds_lang/src/SystemFolders.cpp" "${UPDRAFT_ROOT}/libs/uds_runtime/src/IniText.cpp" "${UPDRAFT_ROOT}/libs/uds_runtime/src/JsonPath.cpp")
include("${UPDRAFT_ROOT}/cmake/OldHelp.cmake")
updraft_old_help(_help)
add_library(updraft_legacy_core STATIC ${_core} "${_help}" "${UPDRAFT_ROOT}/libs/legacy/cross/NoRandom.cpp" "${UPDRAFT_ROOT}/libs/legacy/cross/LastWords.cpp" "${UPDRAFT_ROOT}/libs/legacy/cross/Secured.cpp" "${UPDRAFT_ROOT}/libs/legacy/cross/Tls.cpp"
  "${UPDRAFT_ROOT}/libs/legacy/cross/Cms.cpp" "${UPDRAFT_ROOT}/libs/legacy/cross/Der.cpp" "${UPDRAFT_ROOT}/libs/legacy/cross/Authorities.cpp" "${UPDRAFT_ROOT}/libs/legacy/cross/Authenticode.cpp" "${UPDRAFT_ROOT}/libs/legacy/cross/Names.cpp")
target_compile_features(updraft_legacy_core PUBLIC cxx_std_20)
set_source_files_properties("${UPDRAFT_ROOT}/libs/base/src/BuildVersion.cpp" PROPERTIES COMPILE_DEFINITIONS UPDRAFT_BUILD_VERSION_TEXT="${PROJECT_VERSION}")
# The same for resources. A Mac's has one digit each for the second and the third number: 9 stands for more, and the text beside it is right.
set(_version "${CMAKE_CURRENT_BINARY_DIR}/version")
string(REPLACE "." "," UPDRAFT_VERSION_NUMBERS "${PROJECT_VERSION}.0")
set(_minor ${PROJECT_VERSION_MINOR})
set(_patch ${PROJECT_VERSION_PATCH})
foreach(_part IN ITEMS _minor _patch)
  if(${_part} GREATER 9)
    set(${_part} 9)
  endif()
endforeach()
configure_file("${UPDRAFT_ROOT}/cmake/updraft_version.h.in" "${_version}/updraft_version.h" @ONLY)
target_compile_definitions(updraft_legacy_core PRIVATE UPDRAFT_SETTINGS_PLAIN)
target_include_directories(updraft_legacy_core PUBLIC "${UPDRAFT_ROOT}/libs/base/include" "${UPDRAFT_ROOT}/libs/model/include"
  "${UPDRAFT_ROOT}/libs/legacy/include" "${UPDRAFT_ROOT}/libs/settings/include" "${UPDRAFT_ROOT}/libs/discover/include"
  "${UPDRAFT_ROOT}/libs/fleet/include" "${UPDRAFT_ROOT}/libs/files/include" "${UPDRAFT_ROOT}/libs/day_rules/include" "${UPDRAFT_ROOT}/libs/script_text/include" "${UPDRAFT_ROOT}/libs/rule_lang/include" "${UPDRAFT_ROOT}/libs/stuffit/include" "${UPDRAFT_ROOT}/libs/bundle/include" "${UPDRAFT_ROOT}/libs/package/include" "${UPDRAFT_ROOT}/libs/uds_lang/include" "${UPDRAFT_ROOT}/libs/uds_runtime/include" "${UPDRAFT_ROOT}/libs/legacy/cross" "${_gen}"
  "${UPDRAFT_ROOT}/libs/sealed/include" "${UPDRAFT_ROOT}/libs/live/include" "${UPDRAFT_ROOT}/libs/desk/include" "${UPDRAFT_ROOT}/libs/sound/include" "${_version}")
target_link_libraries(updraft_legacy_core PUBLIC legacy_sodium legacy_utf8proc legacy_mbedtls legacy_zlib)
if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
  target_compile_definitions(updraft_legacy_core PRIVATE UPDRAFT_OLD_CHARCONV)   # the system's own C++ library, which may be old
endif()
foreach(_t IN ITEMS legacy_sodium legacy_utf8proc legacy_mbedtls legacy_zlib updraft_legacy_core)
  target_compile_options(${_t} PRIVATE -ffunction-sections -fdata-sections)
endforeach()
target_link_options(updraft_legacy_core INTERFACE $<IF:$<STREQUAL:${CMAKE_SYSTEM_NAME},Darwin>,-Wl$<COMMA>-dead_strip,-Wl$<COMMA>-gc-sections>)
# In a Windows program an unwind table counts as a use of its function, so nothing with one is ever dropped. Without them
# the functions that make keys go (tools/oldsystems/check_no_keys.py); nothing here throws through this code and catches it.
target_compile_options(legacy_sodium PRIVATE -fno-asynchronous-unwind-tables -fno-unwind-tables)
target_compile_options(legacy_mbedtls PRIVATE -fno-asynchronous-unwind-tables -fno-unwind-tables)
set_source_files_properties("${UPDRAFT_ROOT}/libs/base/src/Crypto.cpp" "${UPDRAFT_ROOT}/libs/base/src/Sha256.cpp" "${UPDRAFT_ROOT}/libs/sealed/src/Handshake.cpp" "${UPDRAFT_ROOT}/libs/sealed/src/SecureChannel.cpp" PROPERTIES COMPILE_OPTIONS "-fno-exceptions;-fno-asynchronous-unwind-tables;-fno-unwind-tables")
