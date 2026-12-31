// +--------------------------------------------------------------------------------------------------+
// | File:        NativePackaging.h                                                                   |
// | Description: The updraftctl commands that wrap a setup program into a Debian package or an RPM,  |
// |              on any system.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// Native Linux packages around the setup program, plus what they share with the macOS .pkg.
//   deb PKG.upkg -o acme.deb --stub updraft-setup   a Debian package; its post-install script runs the setup silently
//   rpm PKG.upkg -o acme.rpm --stub updraft-setup   the same as an RPM
// Both are written by this program (no dpkg-deb / rpmbuild needed, so they can be made on any OS). The layout is the
// one the macOS .pkg uses: the setup program and the .upkg sit in a fixed place and a script runs them with /S.
int cmdDeb(const std::vector<std::string>& args);

int cmdRpm(const std::vector<std::string>& args);
