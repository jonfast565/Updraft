// +--------------------------------------------------------------------------------------------------+
// | File:        Ring.h                                                                              |
// | Description: A key ring of its own for one test; the one in memory afterwards.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ConsoleCoreStore.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/ThisComputer.h"
#include "updraft/base/Fs.h"
#include "updraft/keys/KeyRing.h"

#include <QString>
#include <QTemporaryDir>

using namespace updraft;

// A key ring of its own for one test; the one in memory afterwards.
struct Ring
{
    QTemporaryDir dir;
    std::shared_ptr<ConsoleCoreStore> store = std::make_shared<ConsoleCoreStore>();
    test::Operator alex = test::Operator::everything("Alex");
    test::Operator sam
    {
        "Sam",
        { "run-script", "job" }
    };
    test::TestFleet fleet = test::Operators::fleet({ &alex, &sam });
    test::ThisComputer here{ fleet };
    std::string key = alex.pair.secretKey;
    std::string why;

    Ring()
    {
        fleet.account(alex.id()).may.emplace_back(Right::kEnroll);
        test::ThisComputer::know(fleet);
        reopen();
    }

    ~Ring()
    {
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void reopen()
    {
        keys::KeyRing::use(std::make_unique<keys::KeyRing>(store, dir.filePath("keys.json").toStdString()));
    }

    void save() { REQUIRE_MESSAGE(keys::KeyRing::shared().add(key, &why), why); }

    // From now on two people sign these.
    void needsTwo(const std::vector<std::string>& actions)
    {
        fleet.file.twoPersonActions = actions;
        ++fleet.file.serial;
        REQUIRE(keys::KnownFleet::shared().take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Changed);
    }

    QString file(const char* name, const std::string& k) const
    {
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath(name).toStdString(), base::Crypto::toBase64(k)));
        return dir.filePath(name);
    }
};
