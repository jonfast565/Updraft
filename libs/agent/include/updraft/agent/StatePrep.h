#pragma once
#include "updraft/agent/Export.h"

#include <QString>
#include <QStringList>

namespace updraft::agent {

// Run by the installer (`updraftd prepare-state`, as root/Administrators) before the agent's first start, so that a
// state directory or config another user created first (on Windows anyone may create folders in ProgramData) is never
// trusted:
//  - a state directory that is a link, or owned by anyone but this user/root (SYSTEM/Administrators), is moved aside
//    whole and created anew;
//  - one we own is restricted (POSIX 0700; Windows: protected DACL for SYSTEM, Administrators, this user), then every
//    entry in it that fails isTrustedPath() (someone else's, a link, writable by others) is moved to a quarantine
//    directory beside it;
//  - an untrusted config is moved aside; a missing config is created from `sample` (owner-only).
// Nothing is deleted: what was moved aside is listed in *done for the operator. Separators may be '/' or '\\'.
// The Windows branch of the checks is untested.
UPDRAFT_AGENT_EXPORT bool prepareStateDir(const QString &stateDir, const QString &config, const QString &sample,
                                          QStringList *done, QString *err);

} // namespace updraft::agent
