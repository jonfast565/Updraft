# Qt adapters for the GUI: base's JSON, text, time and versions in Qt types. Only Qt code links it; the backend
# speaks base's types.
updraft_add_library(qt_convert
  SOURCES include/updraft/qt_convert/QtJson.h include/updraft/qt_convert/QtBytes.h include/updraft/qt_convert/QtText.h include/updraft/qt_convert/QtTime.h
          include/updraft/qt_convert/QtVersion.h src/QtVersion.cpp
  PUBLIC_LIBS Updraft::base Qt6::Core)
