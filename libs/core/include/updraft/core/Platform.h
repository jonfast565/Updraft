#pragma once
// QString spellings of base::Platform for code that still speaks Qt.
#include "updraft/base/Platform.h"

#include <QString>

namespace updraft {

using base::Arch;
using base::Os;

inline Os currentOs() { return base::Platform::currentOs(); }
inline Arch currentArch() { return base::Platform::currentArch(); }
inline QString osName(Os os) { return QString::fromStdString(base::Platform::osName(os)); }
inline QString archName(Arch a) { return QString::fromStdString(base::Platform::archName(a)); }
inline QString currentPlatformId() { return QString::fromStdString(base::Platform::currentPlatformId()); }
inline QString machineId() { return QString::fromStdString(base::Platform::machineId()); }

} // namespace updraft
