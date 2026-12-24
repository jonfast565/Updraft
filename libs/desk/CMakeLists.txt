# Seeing and controlling a desktop: the one Desktop interface with its backends, the picture codecs, the encrypted
# session and the macro player. Standard C++20; each platform's own code is in src/mac, src/win and src/linux. The
# network is libs/desk_net's.
set(_sources src/Types.cpp src/Pixels.cpp src/KeyMap.cpp src/Codec.cpp src/Tiles.cpp src/RunTiles.cpp src/RunTilesDecoder.cpp src/Wire.cpp src/Pacer.cpp src/MacroPlayer.cpp
             src/MacroRecorder.cpp src/TestDesktop.cpp src/HostSession.cpp src/ViewerSession.cpp)
set(_libs Updraft::zstd)
set(_defines)
if(APPLE)
  list(APPEND _sources src/mac/MacDesktop.mm src/mac/VideoToolbox.mm)
  list(APPEND _libs "-framework AppKit" "-framework ApplicationServices" "-framework CoreMedia" "-framework CoreVideo"
                    "-framework ScreenCaptureKit" "-framework VideoToolbox")
elseif(WIN32)
  list(APPEND _sources src/win/WinDesktop.cpp src/win/MediaFoundation.cpp)
  list(APPEND _libs d3d11 dxgi mfplat mf mfuuid wmcodecdspuuid strmiids ole32 oleaut32 user32 gdi32 wtsapi32 uuid)
else()
  include(DeskLinux.cmake)
endif()
updraft_add_library(desk SOURCES ${_sources} PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::sealed PRIVATE_LIBS ${_libs})
target_include_directories(updraft_desk PRIVATE src)
target_compile_definitions(updraft_desk PRIVATE ${_defines})
if(APPLE)
  set_source_files_properties(src/mac/MacDesktop.mm src/mac/VideoToolbox.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
