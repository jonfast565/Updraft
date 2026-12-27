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

using updraft::uds::SystemProbe;

namespace reference
{

QString firstVersion(const QString& text)
{
    static const QRegularExpression re(QStringLiteral("(\\d+(?:\\.\\d+)+)"));
    const auto m = re.match(text);
    return m.hasMatch() ? m.captured(1) : QString();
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
        const QStringList w = line.simplified().split(u' ');

        if (w.size() < 2 || w[0] != family)
        {
            continue;
        }

        const QVersionNumber v = QVersionNumber::fromString(w[1]);
        if ((major < 0 || v.majorVersion() == major) && v > best)
        {
            best = v;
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

    QString s;

    for (int i = r.bounded(7); i >= 0; --i)
    {
        s += QString::fromLatin1(parts[r.bounded(int(std::size(parts)))]);
    }

    return s;
}

}

class TstUdsProbe : public QObject
{
public:
    void versionsCompareAsQt()
    {
        QRandomGenerator r(5);
        for (int i = 0; i < 50000; ++i)
        {
            const QString a = randomVersionText(r);
            const QString b = randomVersionText(r);
            REQUIRE_MESSAGE(SystemProbe::atLeast(a.toStdString(), b.toStdString()) == reference::atLeast(a, b),
                            qPrintable(a + " >= " + b));
            const auto sa = SystemProbe::segments(a.toStdString());
            UPDRAFT_COMPARE(QString::fromStdString(SystemProbe::format(sa)), QVersionNumber::fromString(a).toString());
            const QString text = randomVersionText(r) + u' ' + randomVersionText(r);
            UPDRAFT_COMPARE(QString::fromStdString(SystemProbe::firstVersion(text.toStdString())),
                            reference::firstVersion(text));
        }
    }

    void newestRuntimeAsQt()
    {
        QRandomGenerator r(11);

        static const char* fam[] =
        {
            "Microsoft.NETCore.App", "Microsoft.WindowsDesktop.App", "Microsoft.AspNetCore.App", "Other"
        };

        for (int i = 0; i < 5000; ++i)
        {
            QString listing;

            for (int n = r.bounded(6); n > 0; --n)
            {
                listing += QString::fromLatin1(fam[r.bounded(4)]) + (r.bounded(2) ? "  " : " ") + randomVersionText(r) +
                           " [/usr/share]\n";
            }

            const QString need = r.bounded(3) ? randomVersionText(r) : QString();
            const QString family = QString::fromLatin1(fam[r.bounded(4)]);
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
