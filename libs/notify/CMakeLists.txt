# Desktop notifications, decided in one place: which events may speak (categories, mute), how often (de-duplication, a rate
# cap) and how they are grouped. Core only; the real delivery (the system tray) lives in ui_style's TraySink.
updraft_add_library(notify
  SOURCES include/updraft/notify/Notifier.h src/Notifier.cpp
  PUBLIC_LIBS Qt6::Core)
