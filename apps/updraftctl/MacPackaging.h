#pragma once
#include <QStringList>

// macOS distribution formats around the setup wizard (MacPackaging.cpp). Each takes the argv tail starting at the
// command name and returns the process exit code.
//   macapp PKG.upkg -o Acme.app   a signable app bundle: the wizard as its executable, the package as a resource
//   dmg    Acme.app -o Acme.dmg   a compressed disk image with the app and an Applications link
//   pkg    Acme.app -o Acme.pkg   an Installer package (MDM, admins) that runs the app silently after copying it
int cmdMacApp(const QStringList &args);
int cmdDmg(const QStringList &args);
int cmdMacPkg(const QStringList &args);
