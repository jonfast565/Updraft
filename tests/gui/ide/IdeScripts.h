// +--------------------------------------------------------------------------------------------------+
// | File:        IdeScripts.h                                                                        |
// | Description: A sample installer script with a page of its own, for the tests of the IDE.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

// A script with a page of its own, for the tests of the IDE.
namespace updraft::test
{

inline constexpr const char* kForm = R"(Product "form"
Name "Form"
Version "1.0.0"
InstallDir "$APPDIR/Form"
Var WHO    ; who
Var MORE
Var DETAIL
Page welcome
Page custom "opts" "Options"
  Field text WHO "Your name" "anon" /required   ; first
  Field check MORE "More" "0"
  Field text DETAIL "Detail" /if MORE
PageEnd
Page instfiles
Page finish
Section "Main"
  SetOutPath "$INSTDIR"
  File /r "*"
  FileWrite "$INSTDIR/who.txt" "$WHO"
SectionEnd
)";

} // namespace updraft::test
