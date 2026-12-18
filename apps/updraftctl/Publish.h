#pragma once
#include <QStringList>

// Publisher commands (M6). Each takes the argv tail starting at the command name and returns the process exit code.
int cmdKeygen(const QStringList &args);
int cmdDelta(const QStringList &args);
int cmdSignPackage(const QStringList &args);   // sign-package FILE.upkg --key K
int cmdRelease(const QStringList &args);   // release create ...
int cmdPolicy(const QStringList &args);    // policy show|promote|rollout|recall|unrecall|pin|unpin|override|clear-override
int cmdVerify(const QStringList &args);
