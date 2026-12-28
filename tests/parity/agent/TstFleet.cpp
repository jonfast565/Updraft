// Fleet reports: agents report each job to updraftfleetd (queued while it is unreachable), admins read the
// summary with updraftctl fleet status, and policy promote/rollout warn when the newest version fails too often.
#include "../../../apps/updraft-fleet-server/CommandQueue.h"
#include "../../../apps/updraft-fleet-server/FleetServer.h"
#include "../../../apps/updraft-fleet-server/FleetSummary.h"
#include "../../../apps/updraft-fleet-server/MachineStore.h"
#include "../../../apps/updraft-fleet-server/ReportStore.h"
#include "../../gui/support/FleetServerTest.h"
#include "../../gui/support/QtTestUtil.h"
#include "support/TestUtil.h"
#include "updraft/agent/HoldRule.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/base/Time.h"
#include "updraft/db/QtDb.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/qt_convert/QtBytes.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/qt_convert/QtVersion.h"

#include <QCryptographicHash>
#include <QDate>
#include <QDeadlineTimer>
#include <QHash>
#include <QJsonDocument>
#include <QList>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QProcess>
#include <QTime>
#include <QTimeZone>

using namespace updraft;
using namespace updraft::agent;
static std::string engineErr; // what the engine said last (its calls take std strings)

namespace
{

using updraft::QtDb;

// The Qt server's summary, kept as the reference for FleetSummary. Per product: what each machine runs now (its last
// successful install), how the newest version is doing, which errors happen where, and which machines have gone quiet.
QJsonObject qtSummary(updraft::db::Database& db, const QString& productFilter, const QString& channelFilter,
                      int staleDays, const QDateTime& now)
{
    struct Machine
    {
        QString version;
        QString channel;
        QString lastSeen;
    };

    struct Product
    {
        QMap<QString, Machine> machines;
        QMap<QString, int> outcomes;
        QMap<QPair<QString, QString>, int> failures; // (version, error_code) -> count
        int rollbacks = 0;
        QHash<QString, QPair<int, int>> attempts; // version -> (attempts, failed)
    };

    QMap<QString, Product> products;
    const updraft::db::Params filter =
        productFilter.isEmpty() ? updraft::db::Params{} : updraft::db::Params{ QtDb::text(productFilter) };

    const auto reportRows = db.query(
        productFilter.isEmpty()
            ? "SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports ORDER BY id"
            : "SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports WHERE product = ? ORDER BY id",
        filter);
    for (const updraft::db::Row& q : reportRows.value_or(updraft::db::Rows{}))
    {
        Product& product = products[QtDb::str(q, 0)];
        Machine& machine = product.machines[QtDb::str(q, 1)];
        const QString version = QtDb::str(q, 2);
        const QString outcome = QtDb::str(q, 5);
        const QString kind = QtDb::str(q, 8);

        if (machine.version.isEmpty())
        {
            machine.version = QtDb::str(q, 3); // what it had before its first report
        }

        if (outcome == u"succeeded")
        {
            machine.version = version;
        }

        if (!QtDb::str(q, 4).isEmpty())
        {
            machine.channel = QtDb::str(q, 4);
        }

        machine.lastSeen = QtDb::str(q, 9);
        product.outcomes[outcome]++;

        const bool failed = outcome == u"failed" || outcome == u"rolledback";

        if (failed)
        {
            product.failures[{ version, QtDb::str(q, 6) }]++;
        }

        if (q.integer(7))
        {
            product.rollbacks++;
        }

        if (kind == u"rollback" || outcome == u"awaiting-approval")
        {
            continue;
        }

        auto& attempt = product.attempts[version];

        attempt.first++;

        if (failed)
        {
            attempt.second++;
        }
    }

    // The snapshots: what a machine has right now is more current than the last install it reported
    struct Ready
    {
        QString version;
        QString reason;
        QString at;
        QString machine;
    };

    QMap<QString, QList<Ready>> readyByProduct;

    {
        const auto stateRows = db.query(
            productFilter.isEmpty()
                ? "SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state"
                : "SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state WHERE product = ?",
            filter);
        for (const updraft::db::Row& sq : stateRows.value_or(updraft::db::Rows{}))
        {
            Product& product = products[QtDb::str(sq, 0)];
            Machine& machine = product.machines[QtDb::str(sq, 1)];

            if (!QtDb::str(sq, 2).isEmpty())
            {
                machine.version = QtDb::str(sq, 2);
            }

            if (!QtDb::str(sq, 3).isEmpty())
            {
                machine.channel = QtDb::str(sq, 3);
            }

            if (machine.lastSeen.isEmpty() || QtDb::str(sq, 7) > machine.lastSeen)
            {
                machine.lastSeen = QtDb::str(sq, 7);
            }

            if (QtDb::str(sq, 4).isEmpty())
            {
                continue;
            }

            readyByProduct[QtDb::str(sq, 0)]
                << Ready
                {
                    QtDb::str(sq, 4),
                    QtDb::str(sq, 5),
                    QtDb::str(sq, 6),
                    QtDb::str(sq, 1)
                };
        }
    }

    const QDateTime staleBefore = now.addDays(-staleDays);
    QJsonArray out;

    for (auto it = products.cbegin(); it != products.cend(); ++it)
    {
        const Product& otherProduct = it.value();
        QMap<QString, int> versions;
        QJsonArray stale;
        int count = 0;

        for (auto m = otherProduct.machines.cbegin(); m != otherProduct.machines.cend(); ++m)
        {
            if (!channelFilter.isEmpty() && m->channel != channelFilter)
            {
                continue;
            }

            ++count;
            versions[m->version.isEmpty() ? QStringLiteral("(none)") : m->version]++;

            if (QDateTime::fromString(m->lastSeen, Qt::ISODate) < staleBefore)
            {
                stale.append(
                    QJsonObject{ { "machine", m.key() }, { "version", m->version }, { "last_seen", m->lastSeen } });
            }
        }

        if (count == 0)
        {
            continue;
        }

        QJsonArray va;

        for (auto v = versions.cbegin(); v != versions.cend(); ++v)
        {
            va.append(QJsonObject{ { "version", v.key() }, { "machines", v.value() } });
        }

        QJsonArray fa;

        for (auto f = otherProduct.failures.cbegin(); f != otherProduct.failures.cend(); ++f)
        {
            fa.append(
                QJsonObject
                {
                    { "version", f.key().first },
                    { "error_code", f.key().second.isEmpty() ? QStringLiteral("unknown") : f.key().second },
                    { "count", f.value() }
                });
        }

        QJsonObject outcomes;

        for (auto o = otherProduct.outcomes.cbegin(); o != otherProduct.outcomes.cend(); ++o)
        {
            outcomes[o.key()] = o.value();
        }

        QJsonObject product
        {
            {
                "product",
                it.key()
            },
            {
                "machines",
                count
            },
            {
                "versions",
                va
            },
            {
                "outcomes",
                outcomes
            },
            {
                "failures",
                fa
            },
            {
                "rollbacks",
                otherProduct.rollbacks
            },
            {
                "stale",
                stale
            }
        };

        // downloaded and waiting, by version and why; and when they will install
        QMap<QPair<QString, QString>, int> ready;
        QMap<QString, int> scheduled;

        for (const Ready& r : readyByProduct.value(it.key()))
        {
            if (!channelFilter.isEmpty() && otherProduct.machines.value(r.machine).channel != channelFilter)
            {
                continue;
            }

            ready[{ r.version, r.reason }]++;

            if (!r.at.isEmpty() && (r.reason == u"scheduled" || r.reason == u"window"))
            {
                scheduled[r.at]++;
            }
        }

        if (!ready.isEmpty())
        {
            QJsonArray ra;

            for (auto r = ready.cbegin(); r != ready.cend(); ++r)
            {
                ra.append(QJsonObject
                {
                    { "version", r.key().first },
                    { "reason", r.key().second },
                    { "machines", r.value() }
                });
            }

            product["ready"] = ra;
        }

        if (!scheduled.isEmpty())
        {
            QJsonArray sa;

            for (auto s = scheduled.cbegin(); s != scheduled.cend(); ++s)
            {
                sa.append(QJsonObject{ { "install_at", s.key() }, { "machines", s.value() } });
            }

            product["scheduled"] = sa;
        }

        std::optional<updraft::QtVersion> newest;

        for (auto a = otherProduct.attempts.cbegin(); a != otherProduct.attempts.cend(); ++a)
        {
            if (const auto version = updraft::QtVersion::parse(a.key()); version && (!newest || *newest < *version))
            {
                newest = version;
            }
        }

        if (newest)
        {
            const auto value = otherProduct.attempts.value(newest->toString());
            product["newest"] =
                QJsonObject
            {
                {
                    "version",
                    newest->toString()
                },
                {
                    "attempts",
                    value.first
                },
                {
                    "failed",
                    value.second
                },
                {
                    "failure_rate",
                    value.first ? double(value.second) / value.first : 0.0
                }
            };
        }

        out.append(product);
    }

    return { { "products", out } };
}

}

class TstFleet : public QObject
{
public:
    // FleetSummary gives what the Qt server's summary gave, for every filter, over reports and snapshots that reach
    // each branch (failures with and without a code, rollbacks, approvals, ready/scheduled, stale, channels).
    void fleetSummaryMatchesTheOldCode()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);

        REQUIRE_MESSAGE(db, err.c_str());

        MachineStore machines(*db);
        CommandQueue commands(*db);
        ReportStore reports(*db, machines, commands);

        REQUIRE((reports.createTables(&err) && machines.createTables(&err) && commands.createTables(&err)));

        const auto report =
            [](const char* m, const char* product, const char* version, const char* outcome, QJsonObject extra = {})
        {
            extra.insert("machine", m);
            extra.insert("product", product);
            extra.insert("version", version);
            extra.insert("outcome", outcome);
            return extra;
        };

        const auto at = [](const char* iso)
        {
            return updraft::base::Time::parseIso(iso).value();
        };

        REQUIRE(reports.store(updraft::QtJson::fromQt(QJsonArray
        {
            report("aaaaaaaa01", "acme", "1.0.0", "succeeded", { { "channel", "stable" } }),
            report("aaaaaaaa02", "acme", "1.0.0", "succeeded", { { "channel", "beta" } }),
            report("aaaaaaaa03", "acme", "2.0.0", "failed",
                   { { "from", "1.0.0" }, { "error_code", "verify" }, { "channel", "stable" } }),
            report("aaaaaaaa04", "tool", "0.9.0", "succeeded")
        }),
                              at("2026-01-01T10:00:00Z")) == 4);
        REQUIRE(
            reports.store(
                updraft::QtJson::fromQt(QJsonArray
                {
                    report("aaaaaaaa01", "acme", "2.0.0", "rolledback", { { "rollback", true } }),
                    report("aaaaaaaa02", "acme", "2.0.0", "succeeded"),
                    report("aaaaaaaa03", "acme", "2.0.0", "failed"),
                    report("aaaaaaaa03", "acme", "1.0.0", "succeeded", { { "kind", "rollback" } }),
                    report("aaaaaaaa05", "acme", "2.0.0", "awaiting-approval", { { "from", "1.0.0" } }),
                    QJsonObject
                    {
                        { "type", "state" },
                        { "machine", "aaaaaaaa06" },
                        {
                            "products",
                            QJsonArray
                            {
                                QJsonObject
                                {
                                    { "product", "acme" },
                                    { "installed", "1.0.0" },
                                    { "channel", "stable" },
                                    { "ready", "2.0.0" },
                                    { "ready_reason", "scheduled" },
                                    { "install_at", "2026-03-29T03:00:00Z" }
                                }
                            }
                        }
                    },
                    QJsonObject
                    {
                        { "type", "state" },
                        { "machine", "aaaaaaaa07" },
                        {
                            "products",
                            QJsonArray
                            {
                                QJsonObject
                                {
                                    { "product", "acme" },
                                    { "channel", "beta" },
                                    { "ready", "2.0.0" },
                                    { "ready_reason", "approval" }
                                }
                            }
                        }
                    }
                }),
                at("2026-03-28T10:00:00Z")) == 7);

        const QDateTime now(QDate(2026, 3, 29), QTime(12, 0), QTimeZone::UTC);

        struct Case
        {
            const char* product;
            const char* channel;
            int stale;
        };

        for (const Case& c :
             {
                 Case
                 {
                     "",
                     "",
                     7
                 },
                 Case
                 {
                     "acme",
                     "",
                     7
                 },
                 Case
                 {
                     "acme",
                     "stable",
                     7
                 },
                 Case
                 {
                     "acme",
                     "beta",
                     0
                 },
                 Case
                 {
                     "tool",
                     "",
                     400
                 },
                 Case
                 {
                     "none",
                     "",
                     7
                 },
                 Case
                 {
                     "",
                     "nightly",
                     7
                 }
             })
        {
            const QJsonObject expected = qtSummary(*db, c.product, c.channel, c.stale, now);
            const QJsonObject actual = updraft::QtJson::toQt(FleetSummary(*db).build({ c.product, c.channel, c.stale },
                                                                                     updraft::QtTime::toStd(now)))
                                           .toObject();

            UPDRAFT_COMPARE(QJsonDocument(actual).toJson(), QJsonDocument(expected).toJson());
        }

        const QJsonObject acme = qtSummary(*db, "acme", "", 0, now)
                                     .value("products")
                                     .toArray()
                                     .at(0)
                                     .toObject(); // the data reaches every branch

        UPDRAFT_COMPARE(acme.value("machines").toInt(), 6);
        REQUIRE((acme.contains("ready") && acme.contains("scheduled") && acme.contains("newest")));
        REQUIRE((!acme.value("stale").toArray().isEmpty() && !acme.value("failures").toArray().isEmpty()));
    }

    void reportFactsMatchTheOldCode()
    {
        using updraft::agent::ReportFacts;
        const QByteArray key = "c29tZSBwdWJsaXNoZXIga2V5";
        const QByteArray id = "MACHINE-ID-1";
        const QByteArray old = QCryptographicHash::hash(key + '|' + id, QCryptographicHash::Sha256).toHex().left(32);

        UPDRAFT_COMPARE(
            QByteArray::fromStdString(MachineKey::idFor(QByteArray::fromBase64(key).toStdString(), id.toStdString())),
            old);

        const QList<QPair<const char*, const char*>> cases =
        {
            {
                "",
                ""
            },
            {
                "resolve: no release",
                "resolve"
            },
            {
                "verify: bad signature",
                "verify"
            },
            {
                "download: HTTP 404",
                "download"
            },
            {
                "preflight: disk",
                "preflight"
            },
            {
                "health check failed",
                "health"
            },
            {
                "cancelled",
                "cancelled"
            },
            {
                "download: cancelled",
                "cancelled"
            },
            {
                "resolve: cancelled",
                "cancelled"
            },
            {
                "cancelled by user",
                "install"
            },
            {
                "/Users/x/app: denied",
                "install"
            },
            {
                "verifying",
                "install"
            }
        };

        for (const auto& [error, code] : cases)
        {
            UPDRAFT_COMPARE(QString::fromStdString(ReportFacts::errorCode(error)), QString::fromLatin1(code));
        }
    }
};

UPDRAFT_CASE(TstFleet, fleetSummaryMatchesTheOldCode)
UPDRAFT_CASE(TstFleet, reportFactsMatchTheOldCode)
