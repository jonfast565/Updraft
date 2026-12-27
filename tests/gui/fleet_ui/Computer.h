// +--------------------------------------------------------------------------------------------------+
// | File:        Computer.h                                                                          |
// | Description: A computer of its own: a key ring and a fleet in memory, nothing of either known    |
// |              yet.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SettingsQuickStore.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/ThisComputer.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QMetaProperty>
#include <QTemporaryDir>
#include <QString>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

// A computer of its own: a key ring and a fleet in memory, nothing of either known yet.
struct Computer
{
    QTemporaryDir dir;
    std::shared_ptr<SettingsQuickStore> store = std::make_shared<SettingsQuickStore>();
    test::Operator alex = test::Operator::everything("Alex from IT");
    test::TestFleet fleet = test::Operators::fleet({ &alex });
    test::ThisComputer here;
    std::string why;

    Computer() { keys::KeyRing::use(std::make_unique<keys::KeyRing>(store, path("keys.json"))); }

    ~Computer()
    {
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    std::string path(const QString& name) const { return dir.filePath(name).toStdString(); }

    QString file(const QString& name, const std::string& bytes) const
    {
        REQUIRE(base::Fs::writeFileAtomic(path(name), bytes));
        return dir.filePath(name);
    }

    QString key(const QString& name, const std::string& secret) const
    {
        return file(name, base::Crypto::toBase64(secret));
    }

    QString root(const QString& name, const test::TestFleet& f) const { return file(name, f.root.front().pem()); }
};
