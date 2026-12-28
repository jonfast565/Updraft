// SystemProbe against the Qt calls it replaces in Prerequisites (QVersionNumber, QRegularExpression,
// QOperatingSystemVersion, QStorageInfo).
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/uds/SystemProbe.h"

#include <QDir>
#include <QOperatingSystemVersion>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QtCore>
#include <QVersionNumber>
#include <QString>
#include <QStringList>
#include <cstdlib>

using updraft::uds::SystemProbe;

namespace reference
{

QString firstVersion(const QString& text)
{
    static const QRegularExpression re(QStringLiteral("(\\d+(?:\\.\\d+)+)"));
    const auto match = re.match(text);

    return match.hasMatch() ? match.captured(1) : QString();
}

bool atLeast(const QString& have, const QString& need)
{
    if (need.isEmpty())
    {
        return true;
    }

    if (have.isEmpty())
    {
        return false;
    }

    return QVersionNumber::fromString(have) >= QVersionNumber::fromString(need);
}

QString newest(const QString& listing, const QString& family, const QString& need)
{
    QVersionNumber best;

    const int major = need.isEmpty() ? -1 : QVersionNumber::fromString(need).majorVersion();
    for (const QString& line : listing.split(u'\n'))
    {
        const QStringList texts = line.simplified().split(u' ');

        if (texts.size() < 2 || texts[0] != family)
        {
            continue;
        }

        const QVersionNumber number = QVersionNumber::fromString(texts[1]);
        if ((major < 0 || number.majorVersion() == major) && number > best)
        {
            best = number;
        }
    }

    return best.isNull() ? QString() : best.toString();
}

QString osVersion()
{
    const QOperatingSystemVersion cur = QOperatingSystemVersion::current();
    if (cur.type() == QOperatingSystemVersion::Windows || cur.type() == QOperatingSystemVersion::MacOS)
    {
        QStringList parts{ QString::number(cur.majorVersion()) };

        if (cur.minorVersion() >= 0)
        {
            parts << QString::number(cur.minorVersion());
        }

        if (cur.microVersion() >= 0)
        {
            parts << QString::number(cur.microVersion());
        }

        return parts.join(u'.');
    }

    return firstVersion(QSysInfo::kernelVersion());
}

} // namespace reference

namespace
{

QString randomVersionText(QRandomGenerator& r)
{
    static const char* parts[] =
    {
        "0", "1", "2", "10", "00", "014", "38", "33130", ".", ".", ".", "v", "a", "-", " ", "beta", "..", "9", "+",
        "\t", "2147483647", "2147483648", "+-1"
    };

    QString text;

    for (int i = r.bounded(7); i >= 0; --i)
    {
        text += QString::fromLatin1(parts[r.bounded(int(std::size(parts)))]);
    }

    return text;
}

}

class TstUdsProbe : public QObject
{
public:
    void versionsCompareAsQt()
    {
        QRandomGenerator generator(5);
        for (int i = 0; i < 50000; ++i)
        {
            const QString currentRandomVersionText = randomVersionText(generator);
            const QString otherRandomVersionText = randomVersionText(generator);

            REQUIRE_MESSAGE(
                SystemProbe::atLeast(currentRandomVersionText.toStdString(), otherRandomVersionText.toStdString()) ==
                    reference::atLeast(currentRandomVersionText, otherRandomVersionText),
                qPrintable(currentRandomVersionText + " >= " + otherRandomVersionText));

            const auto sa = SystemProbe::segments(currentRandomVersionText.toStdString());

            UPDRAFT_COMPARE(QString::fromStdString(SystemProbe::format(sa)),
                            QVersionNumber::fromString(currentRandomVersionText).toString());

            const QString text = randomVersionText(generator) + u' ' + randomVersionText(generator);

            UPDRAFT_COMPARE(QString::fromStdString(SystemProbe::firstVersion(text.toStdString())),
                            reference::firstVersion(text));
        }
    }

    void newestRuntimeAsQt()
    {
        QRandomGenerator generator(11);

        static const char* fam[] =
        {
            "Microsoft.NETCore.App", "Microsoft.WindowsDesktop.App", "Microsoft.AspNetCore.App", "Other"
        };

        for (int i = 0; i < 5000; ++i)
        {
            QString listing;

            for (int n = generator.bounded(6); n > 0; --n)
            {
                listing += QString::fromLatin1(fam[generator.bounded(4)]) + (generator.bounded(2) ? "  " : " ") +
                           randomVersionText(generator) + " [/usr/share]\n";
            }

            const QString need = generator.bounded(3) ? randomVersionText(generator) : QString();
            const QString family = QString::fromLatin1(fam[generator.bounded(4)]);
            const auto needSeg = SystemProbe::segments(need.toStdString());
            const int major = need.isEmpty() ? -1 : needSeg.empty() ? 0 : int(needSeg[0]);

            UPDRAFT_COMPARE(
                QString::fromStdString(SystemProbe::newestRuntime(listing.toStdString(), family.toStdString(), major)),
                reference::newest(listing, family, need));
        }
    }

    void thisMachineAsQtSeesIt()
    {
        UPDRAFT_COMPARE(QString::fromStdString(SystemProbe::osVersion()), reference::osVersion());

        QTemporaryDir dir;
        const QString missing = dir.filePath("not/yet/there");
        const qint64 qt = QStorageInfo(dir.path()).bytesAvailable();
        const qint64 mine = updraft::base::Fs::freeBytes(missing.toStdString());

        REQUIRE_MESSAGE((mine > 0 && std::llabs(mine - qt) < qt / 100 + (64 << 20)),
                        qPrintable(QString("%1 vs %2").arg(mine).arg(qt)));
        REQUIRE(updraft::base::Fs::freeBytes("") > 0);
#ifndef _WIN32
        REQUIRE(QString::fromStdString(SystemProbe::commandOutput("/bin/sh -c \"echo Python 3.11.2 >&2\""))
                    .contains("3.11.2"));
#endif
        REQUIRE(SystemProbe::commandOutput("no-such-program-updraft --version").empty());
        REQUIRE(SystemProbe::commandOutput("").empty());
    }
};

UPDRAFT_CASE(TstUdsProbe, versionsCompareAsQt)
UPDRAFT_CASE(TstUdsProbe, newestRuntimeAsQt)
UPDRAFT_CASE(TstUdsProbe, thisMachineAsQtSeesIt)
