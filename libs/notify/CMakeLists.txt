# Desktop notification policy, decided in one place: which events may speak (categories, mute), how often (de-duplication,
# a rate cap). Standard C++ only; the Qt Notifier and the real delivery (the system tray) live in ui_style.
updraft_add_library(notify
  SOURCES include/updraft/notify/Gate.h src/Gate.cpp
  PUBLIC_LIBS Updraft::base)
