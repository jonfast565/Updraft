# updraft_lite_core: everything the small client shares with Updraft (libs/lite, libs/model and part of libs/base), with
# libsodium and utf8proc, as one static library for an old system's cross-compiler. Included by the clients' own small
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

set(_gen "${CMAKE_CURRENT_BINARY_DIR}/lite-include")

# The part of libsodium without processor-specific code. RANDOMBYTES_*: no random source is built in (libs/lite/cross/NoRandom.h).
set(_sodium "${sodium_SOURCE_DIR}/src/libsodium")
set(VERSION 1.0.22)
set(SODIUM_LIBRARY_VERSION_MAJOR 26)
set(SODIUM_LIBRARY_VERSION_MINOR 4)
configure_file("${_sodium}/include/sodium/version.h.in" "${_sodium}/include/sodium/version.h" @ONLY)   # it includes its neighbours
file(GLOB_RECURSE _sodium_files "${_sodium}/*.c")
list(FILTER _sodium_files EXCLUDE REGEX "avx|sse|aesni|armcrypto|neon|sysrandom|randombytes_internal")
add_library(lite_sodium STATIC ${_sodium_files})
target_include_directories(lite_sodium PUBLIC "${_sodium}/include" PRIVATE "${_sodium}/include/sodium")
target_compile_definitions(lite_sodium PUBLIC SODIUM_STATIC
  PRIVATE CONFIGURED=1 DEV_MODE=0 RANDOMBYTES_CUSTOM_IMPLEMENTATION RANDOMBYTES_DEFAULT_IMPLEMENTATION=NULL
          $<IF:$<STREQUAL:${CMAKE_CXX_BYTE_ORDER},BIG_ENDIAN>,NATIVE_BIG_ENDIAN=1,NATIVE_LITTLE_ENDIAN=1>)

add_library(lite_utf8proc STATIC "${utf8proc_SOURCE_DIR}/utf8proc.c")
target_include_directories(lite_utf8proc PUBLIC "${utf8proc_SOURCE_DIR}")
target_compile_definitions(lite_utf8proc PUBLIC UTF8PROC_STATIC)

# The export headers the main build generates; nothing is exported here.
foreach(_lib IN ITEMS base model fleet package bundle lite)
  string(TOUPPER ${_lib} _upper)
  file(WRITE "${_gen}/updraft/${_lib}/Export.h.in" "#pragma once\n#define UPDRAFT_${_upper}_EXPORT\n#define UPDRAFT_${_upper}_NO_EXPORT\n")
  configure_file("${_gen}/updraft/${_lib}/Export.h.in" "${_gen}/updraft/${_lib}/Export.h" COPYONLY)
endforeach()

set(_core "")
foreach(_f IN ITEMS Json Version Text TextCodec Time LocalTime Url Crypto)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/base/src/${_f}.cpp")
endforeach()
foreach(_f IN ITEMS AcceptedSerials EnrolCode InstallSchedule MachineKey MachineSettings Manifest Policy Rollout RootChain SealedLetter SealedOutput SealedPost SettingsSchema Signatures SignerLabel Trust TrustFile)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/model/src/${_f}.cpp")
endforeach()
# How commands are read and checked: the agent's own code.
foreach(_f IN ITEMS Collect Command CommandEnvelope CommandSigner DesktopGrant Keys Macro Netboot Packages ScriptLanguages SealedScript Signers Vms Wake)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/fleet/src/${_f}.cpp")
endforeach()
list(APPEND _core "${UPDRAFT_ROOT}/libs/package/src/Tar.cpp" "${UPDRAFT_ROOT}/libs/bundle/src/BundlePack.cpp")
foreach(_f IN ITEMS Paths Address Download Host Files Config State Commands Collector Membership CentralSettings Release Engine Cli MacBinary Charset View Contents
        Payload StuffIt stuffit/Archive stuffit/Fork stuffit/PrefixCode stuffit/OldMethods stuffit/Method13 stuffit/Arsenic)
  list(APPEND _core "${UPDRAFT_ROOT}/libs/lite/src/${_f}.cpp")
endforeach()
add_library(updraft_lite_core STATIC ${_core} "${UPDRAFT_ROOT}/libs/lite/cross/NoRandom.cpp")
target_compile_features(updraft_lite_core PUBLIC cxx_std_20)
target_include_directories(updraft_lite_core PUBLIC "${UPDRAFT_ROOT}/libs/base/include" "${UPDRAFT_ROOT}/libs/model/include"
  "${UPDRAFT_ROOT}/libs/fleet/include" "${UPDRAFT_ROOT}/libs/package/include" "${UPDRAFT_ROOT}/libs/bundle/include"
  "${UPDRAFT_ROOT}/libs/lite/include" "${UPDRAFT_ROOT}/libs/lite/cross" "${_gen}")
target_link_libraries(updraft_lite_core PUBLIC lite_sodium lite_utf8proc)
if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
  target_compile_definitions(updraft_lite_core PRIVATE UPDRAFT_OLD_CHARCONV)   # the system's own C++ library, which may be old
endif()
foreach(_t IN ITEMS lite_sodium lite_utf8proc updraft_lite_core)
  target_compile_options(${_t} PRIVATE -ffunction-sections -fdata-sections)
endforeach()
target_link_options(updraft_lite_core INTERFACE $<IF:$<STREQUAL:${CMAKE_SYSTEM_NAME},Darwin>,-Wl$<COMMA>-dead_strip,-Wl$<COMMA>-gc-sections>)
# In a Windows program an unwind table counts as a use of its function, so nothing with one is ever dropped. Without them
# the functions that make keys go (tools/oldsystems/check_no_keys.py); nothing here throws through this code and catches it.
target_compile_options(lite_sodium PRIVATE -fno-asynchronous-unwind-tables -fno-unwind-tables)
set_source_files_properties("${UPDRAFT_ROOT}/libs/base/src/Crypto.cpp" PROPERTIES COMPILE_OPTIONS "-fno-exceptions;-fno-asynchronous-unwind-tables;-fno-unwind-tables")
