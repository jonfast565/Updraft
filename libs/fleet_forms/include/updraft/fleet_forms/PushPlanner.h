// +--------------------------------------------------------------------------------------------------+
// | File:        PushPlanner.h                                                                       |
// | Description: Works out which machines an action reaches and builds the command from what was     |
// |              chosen in the console.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/PushPlan.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtTime.h"

#include <QJsonArray>
#include <QList>
#include <QSet>

namespace updraft::fleet_ui
{

using PushTarget = fleet::CommandTarget;
using BuiltCommand = fleet::BuiltCommand;

class UPDRAFT_FLEET_FORMS_EXPORT PushPlanner
{
public:
    static bool needsProduct(fleet::CommandAction a) { return fleet::CommandBuilder::needsProduct(a); }

    static PushPlan plan(const QJsonArray& machines, fleet::CommandAction action, const QString& product,
                         const QString& version, const PushTarget& target);
    static QStringList groups(const QJsonArray& machines);   // every host group seen, sorted
    static QStringList products(const QJsonArray& machines); // every product seen, sorted
    static QStringList versions(const QJsonArray& machines,
                                const QString& product); // installed or waiting somewhere, newest first
    static QStringList packageChoices(const QJsonArray& machines,
                                      fleet::Packages::Op op); // names machines report for it
    static QStringList factWords(const QJsonArray& machines,
                                 const QString& key); // the words of a text fact, everywhere
    static QStringList factKeys(const QJsonArray& machines, const QString& prefix,
                                const QStringList& suffixes); // what stands between them

    static BuiltCommand build(fleet::CommandAction a, const QString& product, const QString& version,
                              const PushTarget& t, bool override, const QDateTime& now, qint64 lastSerial,
                              int validForMinutes = 24 * 60, const QString& acceptLicense = {})
    {
        return fleet::CommandBuilder::build(a, product.toStdString(), version.toStdString(), t, override,
                                            QtTime::toStd(now), lastSerial, validForMinutes,
                                            acceptLicense.toStdString());
    }

    static BuiltCommand buildScript(const fleet::Script& s, const PushTarget& t, const QDateTime& now,
                                    qint64 lastSerial, int validForMinutes = 24 * 60)
    {
        return fleet::CommandBuilder::buildScript(s, t, QtTime::toStd(now), lastSerial, validForMinutes);
    }

    // One check per line: NAME KIND VALUE [ARGS...], words split like a command line ("quotes" group). nullopt and *why
    // on a bad line.
    static BuiltCommand buildNetboot(const fleet::Netboot& n, const PushTarget& t, const QDateTime& now,
                                     qint64 lastSerial, int validForMinutes = 24 * 60)
    {
        return fleet::CommandBuilder::buildNetboot(n, t, QtTime::toStd(now), lastSerial, validForMinutes);
    }

    // "open-vm-tools htop=3.3.0-4", as a person types packages, and back.
    static QString packageNames(const fleet::Packages& p);
    static std::vector<fleet::PackageRef> packageRefs(const QString& text);

    static BuiltCommand buildPackages(const fleet::Packages& p, const PushTarget& t, const QDateTime& now,
                                      qint64 lastSerial, int validForMinutes = 24 * 60)
    {
        return fleet::CommandBuilder::buildPackages(p, t, QtTime::toStd(now), lastSerial, validForMinutes);
    }

    static BuiltCommand buildVms(const fleet::Vms& v, const PushTarget& t, const QDateTime& now, qint64 lastSerial,
                                 int validForMinutes = 24 * 60)
    {
        return fleet::CommandBuilder::buildVms(v, t, QtTime::toStd(now), lastSerial, validForMinutes);
    }

    static BuiltCommand buildFetch(const fleet::Fetch& f, const PushTarget& t, const QDateTime& now, qint64 lastSerial,
                                   int validForMinutes = 24 * 60)
    {
        return fleet::CommandBuilder::buildFetch(f, t, QtTime::toStd(now), lastSerial, validForMinutes);
    }

    static std::optional<std::vector<fleet::ScriptCheck>> parseChecks(const QString& text, QString* why);

    static qint64 highestSerial(const QJsonArray& commands, const std::string& account)
    {
        return fleet::CommandBuilder::highestSerial(QtJson::fromQt(commands), account,
                                                    fleet::CommandVerifier::highestAllowedSerial(base::Time::now()));
    }

    static QString summary(const PushPlan& p); // "38 machines will receive it · 2 offline · 4 skipped"

private:
    static QString installedOf(const QJsonObject& m, const QString& product, bool* runs);
    static QStringList versionsOn(const QJsonValue& machine, const QString& product); // installed and waiting there
    // Why a machine doesn't get what is about a product; "" when it does.
    static QString whySkipped(const QJsonObject& machine, fleet::CommandAction action, const QString& product,
                              const QString& version);
    static void addBetween(const QString& key, const QString& prefix, const QStringList& suffixes,
                           QSet<QString>* names);
};

} // namespace updraft::fleet_ui
