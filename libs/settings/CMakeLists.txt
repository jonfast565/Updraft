# The settings of one machine as a person sees and changes them (standard C++20 only): which its own file has beside the fleet's, what they are
# called, the fields they are filled in with, and the one way that file is changed. The console, the agent, its window and the old clients share it.
updraft_add_library(settings
  SOURCES include/updraft/settings/LocalSettings.h src/LocalSettings.cpp src/ProxyAddress.cpp include/updraft/settings/SettingWords.h src/SettingWords.cpp
          include/updraft/settings/SettingPart.h include/updraft/settings/SettingShape.h include/updraft/settings/SettingsFor.h src/BootRules.cpp src/Make.cpp src/PoolForm.h src/PoolForm.cpp src/ProxmoxRules.cpp src/SettingPart.cpp src/SettingShape.cpp src/SystemForms.cpp src/VmRules.cpp src/Words.cpp include/updraft/settings/SettingCheck.h src/Numeric.cpp src/SettingCheck.cpp
          include/updraft/settings/SettingEditor.h src/SettingEditor.cpp include/updraft/settings/OwnSettings.h include/updraft/settings/SettingsEdit.h src/OwnSettings.cpp src/SettingsEdit.cpp
          include/updraft/settings/SettingRow.h include/updraft/settings/SettingRows.h src/SettingRows.cpp include/updraft/settings/SettingDrafts.h src/SettingDrafts.cpp
  PUBLIC_LIBS Updraft::base Updraft::model
  PRIVATE_LIBS Updraft::fleet Updraft::manage Updraft::bundle Updraft::github)
