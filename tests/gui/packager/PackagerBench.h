// +--------------------------------------------------------------------------------------------------+
// | File:        PackagerBench.h                                                                     |
// | Description: A packager on a folder of its own with a key ring in memory and file dialogs        |
// |              answered by the test.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A packager's desk on a folder of its own, with a key ring in memory. Nothing of the person's own computer is read or
// saved.
#include "ProgramSamples.h"
#include "QtTestUtil.h"
#include "support/Compare.h"
#include "support/Current.h"
#include "support/Main.h"
#include "support/Rows.h"
#include "support/Skip.h"
#include "support/Suite.h"
#include "support/Teardowns.h"
#include "support/Test.h"
#include "support/Wait.h"

#include "updraft/base/Crypto.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/packager_ui/PackagerDesk.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QFileInfo>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

namespace updraft::test
{

using packager_ui::PackagerDesk;
using packager_ui::PathPicker;

class PackagerBench
{
public:
    static constexpr char kScript[] = "#!/bin/sh\nexit 0\n";
#ifdef _WIN32
    static constexpr const char* kOurs = "tidy up 1.2.ps1"; // a script that runs on this system
#else
    static constexpr const char* kOurs = "tidy up 1.2.sh";
#endif
    QTemporaryDir dir;
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };
    QStringList answers; // of the file dialogs, in order
    QStringList asked;   // their titles
    QList<QUrl> shown;

    PackagerBench()
    {
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void take(PackagerDesk* d)
    {
        const auto pick = [this](PathPicker::For, const QString& title, const QString&)
        {
            asked << title;
            return answers.isEmpty() ? QString() : answers.takeFirst();
        };

        d->setPick(pick);

        const auto show = [this](const QUrl& at)
        {
            shown << at;
        };

        d->setShow(show);
        d->setSettings(&settings);
        d->output()->setRelease(false);
        d->output()->setFolder(dir.filePath("out"));
    }

    QString put(const QString& name, const std::string& bytes) const
    {
        REQUIRE(writeFile(dir.filePath(name), QByteArray::fromStdString(bytes)));
        return dir.filePath(name);
    }

    QString script(const QString& name = "tidy 1.0.sh") const { return put(name, kScript); }

    QString installer(const char* version = "3.0", const char* company = "") const
    {
        return put("install-thing.exe", ProgramSamples::windows(0x14c, 2, { "Thing", version, company }));
    }

    QString keyFile(const QString& name = "release.key") const
    {
        return put(name, base::Crypto::toBase64(base::Crypto::generateKeyPair().secretKey));
    }

    static void open(PackagerDesk* d, const QString& path)
    {
        QSignalSpy looked(d, &PackagerDesk::looked);

        d->open(path);
        REQUIRE((d->busy() && d->stage() == PackagerDesk::Looking && d->stoppable()));
        REQUIRE(looked.wait(20000));
    }

    // Makes it, and says `yes` to whatever is asked.
    static void make(PackagerDesk* d, bool yes = true)
    {
        REQUIRE_MESSAGE(d->whyNot().isEmpty(), qPrintable(d->whyNot()));

        QSignalSpy finished(d, &PackagerDesk::finished);

        d->make();

        if (!d->question().isEmpty())
        {
            d->answer(yes);
        }
        else
        {
            REQUIRE(d->busy());
        }

        while (d->busy())
        {
            REQUIRE(finished.wait(60000));

            if (!d->question().isEmpty())
            {
                d->answer(yes);
            }
        }
    }
};

} // namespace updraft::test
