#include "support/Test.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/qt_convert/QtVersion.h"

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <optional>

using updraft::QtTime;
using updraft::QtVersion;

// Versions and times on their way between the standard library and the windows.
class TstQtVersion
{
public:
    void versionsKeepTheirParts()
    {
        const auto version = QtVersion::parse(QString("1.20.3-beta.2+build.5"));

        REQUIRE(version);
        REQUIRE((version->major() == 1 && version->minor() == 20 && version->patch() == 3));
        UPDRAFT_COMPARE(version->preRelease(), (QStringList{ "beta", "2" }));
        UPDRAFT_COMPARE(version->build(), QString("build.5"));
        UPDRAFT_COMPARE(version->toString(), QString("1.20.3-beta.2+build.5"));
        UPDRAFT_COMPARE(version->withoutBuild().toString(), QString("1.20.3-beta.2"));
        REQUIRE((version->isPreRelease() && *version == QtVersion(1, 20, 3, { "beta", "2" }, "other")));
        REQUIRE((!QtVersion::parse(QString("1.20")) && !QtVersion::parse(QString())));
    }

    void versionsAreInOrder()
    {
        const QtVersion low(1, 9, 0);
        const QtVersion high(1, 10, 0);

        REQUIRE((low < high && low <= high && high > low && high >= low && low != high && !(low == high)));
        REQUIRE((QtVersion(1, 10, 0, { "rc" }) < high && high.std() == updraft::base::Version(1, 10, 0)));
    }

    void timesAreTheSameInstant()
    {
        const auto time = updraft::base::Time::parseIso("2026-03-29T01:30:00Z").value();
        const QDateTime shown = QtTime::fromStd(time);

        UPDRAFT_COMPARE(shown.toUTC().toString(Qt::ISODate), QString("2026-03-29T01:30:00Z"));
        REQUIRE((shown.timeSpec() == Qt::LocalTime && QtTime::toStd(shown) == time));
        REQUIRE(QtTime::fromStd(std::optional(time)) == shown);
        REQUIRE(!QtTime::fromStd(std::optional<updraft::base::TimePoint>()));
    }
};

UPDRAFT_CASE(TstQtVersion, versionsKeepTheirParts)
UPDRAFT_CASE(TstQtVersion, versionsAreInOrder)
UPDRAFT_CASE(TstQtVersion, timesAreTheSameInstant)
