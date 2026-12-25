# Seeing and controlling a desktop: the one Desktop interface with its backends, the picture codecs, the encrypted
# session and the macro player. Standard C++20; each platform's own code is in src/mac, src/win, src/linux and src/haiku. The
# network is libs/desk_net's.
set(_sources src/Types.cpp src/LocalHold.cpp src/Pixels.cpp src/KeyMap.cpp src/Codec.cpp src/Tiles.cpp src/TilePack.cpp src/KeptTiles.cpp src/MoveFinder.cpp src/PointerPack.cpp src/PointerTeller.cpp src/H264Headers.cpp src/RunTiles.cpp src/RunTilesDecoder.cpp src/Wire.cpp src/Pacer.cpp src/MacroPlayer.cpp
             src/MacroRecorder.cpp src/TestDesktop.cpp src/HostSession.cpp src/ViewerSession.cpp)
set(_libs Updraft::zstd)
set(_defines)
if(APPLE)
  list(APPEND _sources src/mac/MacDesktop.mm src/mac/MacHold.mm src/mac/MacPointer.mm src/mac/VideoToolbox.mm)
  list(APPEND _libs "-framework AppKit" "-framework ApplicationServices" "-framework CoreMedia" "-framework CoreVideo"
                    "-framework ScreenCaptureKit" "-framework VideoToolbox" "-framework IOKit" "-framework Carbon")
elseif(WIN32)
  list(APPEND _sources src/win/WinDesktop.cpp src/win/MediaFoundation.cpp)
  list(APPEND _libs d3d11 dxgi mfplat mf mfuuid wmcodecdspuuid strmiids ole32 oleaut32 user32 gdi32 wtsapi32 uuid)
elseif(HAIKU)
  list(APPEND _sources src/haiku/HaikuDesktop.cpp)
  list(APPEND _libs be)
  # What types and clicks: a device of Haiku's input_server, which the window puts into the person's own add-ons (HaikuDesktop.cpp).
  # What it calls is in the input_server itself, so it is linked with names left open.
  add_library(updraft_input MODULE src/haiku/InputDevice.cpp)
  set_target_properties(updraft_input PROPERTIES PREFIX "" SUFFIX "" OUTPUT_NAME updraft-input LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/apps/updraft")
  target_link_libraries(updraft_input PRIVATE be)
  install(TARGETS updraft_input LIBRARY DESTINATION bin COMPONENT agent)   # beside the window, which gives it to the input_server
else()
  include(DeskLinux.cmake)
endif()
updraft_add_library(desk SOURCES ${_sources} PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::sealed PRIVATE_LIBS ${_libs})
target_include_directories(updraft_desk PRIVATE src)
target_compile_definitions(updraft_desk PRIVATE ${_defines})
if(APPLE)
  set_source_files_properties(src/mac/MacDesktop.mm src/mac/MacHold.mm src/mac/MacPointer.mm src/mac/VideoToolbox.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
