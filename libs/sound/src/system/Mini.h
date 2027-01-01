// +--------------------------------------------------------------------------------------------------+
// | File:        Mini.h                                                                              |
// | Description: What belongs to Mini                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// miniaudio, with only what opens devices: no files, no effects, no mixer.
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_WASAPI
#define MA_ENABLE_COREAUDIO
#define MA_ENABLE_PULSEAUDIO
#define MA_ENABLE_ALSA
#ifdef __APPLE__
#define MA_NO_RUNTIME_LINKING // a signed app links the system's frameworks as they are
#endif
#include <miniaudio.h>
