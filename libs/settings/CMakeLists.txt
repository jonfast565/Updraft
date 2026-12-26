# The settings of one machine as a person sees and changes them (standard C++20 only): which its own file has beside the fleet's, what they are
# called, the fields they are filled in with, and the one way that file is changed. The console, the agent, its window and the old clients share it.
updraft_add_library(settings
  SOURCES include/updraft/settings/LocalSettings.h src/LocalSettings.cpp include/updraft/settings/SettingWords.h src/SettingWords.cpp
          include/updraft/settings/SettingShape.h src/SettingShape.cpp include/updraft/settings/SettingCheck.h src/SettingCheck.cpp
          include/updraft/settings/SettingEditor.h src/SettingEditor.cpp include/updraft/settings/OwnSettings.h src/OwnSettings.cpp
          include/updraft/settings/SettingRows.h src/SettingRows.cpp include/updraft/settings/SettingDrafts.h src/SettingDrafts.cpp
  PUBLIC_LIBS Updraft::base Updraft::model
  PRIVATE_LIBS Updraft::fleet Updraft::manage Updraft::bundle Updraft::github)
