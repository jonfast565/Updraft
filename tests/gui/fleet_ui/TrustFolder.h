// +--------------------------------------------------------------------------------------------------+
// | File:        TrustFolder.h                                                                       |
// | Description: Alex, who may sign, and a fleet server that waits for its first certificate.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/ThisComputer.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

// Alex, who may sign, and a fleet server that waits for its first certificate.
struct TrustFolder
{
    QTemporaryDir files;
    static constexpr std::chrono::hours kAge{ 70 * 24 }; // of the certificate Alex has
    test::TestFleet fleet{ base::Time::now() - kAge };
    base::Crypto::KeyPair alex = base::Crypto::generateKeyPair();
    base::Crypto::KeyPair alexNext = base::Crypto::generateKeyPair();
    const std::vector<std::string> rights{ Right::kPolicy, Right::kRelease, "command:run-script", "command:terminal" };

    explicit TrustFolder(int alexHasDays);

    ~TrustFolder() { test::ThisComputer::forget(); }

    std::string at(const char* name) const { return files.filePath(name).toStdString(); }

    std::string updates() const { return at("updates"); }
};
