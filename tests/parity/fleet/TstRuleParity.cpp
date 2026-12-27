// The std RuleEngine against the Qt engine it replaced (kept here verbatim as the reference): every operator over a
// grid of fact and rule values must give the same verdict and the same evidence text, or the difference is listed below
// as accepted on purpose.
#include "Condition.h"
#include "support/Test.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Finding.h"
#include "updraft/fleet/RuleEngine.h"
#include "updraft/fleet/RuleParser.h"
#include "updraft/fleet/Verdict.h"
#include "updraft/qt_convert/QtVersion.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaType>
#include <QVariant>
#include <QtCore>
#include <functional>
#include <map>
#include <QByteArray>
#include <QObject>
#include <QVariantMap>

using namespace updraft;

namespace old
{

using fleet::RuleOp;

int compareValues(const QVariant& a, const QVariant& b)
{
    bool okA = false;
    bool okB = false;
    const double da = a.toDouble(&okA);
    const double db = b.toDouble(&okB);
    if (okA && okB)
    {
        return da < db ? -1 : (da > db ? 1 : 0);
    }

    return QString::compare(a.toString(), b.toString());
}

using Check = std::function<bool(const QVariant& fact, const QVariant& want)>;

QVariant normalized(const QVariant& v)
{
    return v.typeId() == QMetaType::Bool ? QVariant(v.toBool() ? "true" : "false") : v;
}

bool versionCheck(const QVariant& fact, const QVariant& want, bool wantAtLeast)
{
    const auto version = QtVersion::parse(fact.toString());
    const auto parsedVersion = QtVersion::parse(want.toString());

    if (!version || !parsedVersion)
    {
        return false;
    }

    return wantAtLeast ? *version >= *parsedVersion : *version < *parsedVersion;
}

template <class Pred>
bool versionCompare(const QVariant& fact, const QVariant& want, Pred pred)
{
    const auto version = QtVersion::parse(fact.toString());
    const auto parsedVersion = QtVersion::parse(want.toString());
    return version && parsedVersion && pred(QtVersion::compare(*version, *parsedVersion));
}

const std::map<RuleOp, Check>& checks()
{
    static const std::map<RuleOp, Check> table =
    {
        {
            RuleOp::Eq,
            [](const QVariant& f, const QVariant& w)
            {
                return compareValues(normalized(f), normalized(w)) == 0;
            }
        },
        {
            RuleOp::Ne,
            [](const QVariant& f, const QVariant& w)
            {
                return compareValues(normalized(f), normalized(w)) != 0;
            }
        },
        {
            RuleOp::Lt,
            [](const QVariant& f, const QVariant& w)
            {
                return compareValues(f, w) < 0;
            }
        },
        {
            RuleOp::Le,
            [](const QVariant& f, const QVariant& w)
            {
                return compareValues(f, w) <= 0;
            }
        },
        {
            RuleOp::Gt,
            [](const QVariant& f, const QVariant& w)
            {
                return compareValues(f, w) > 0;
            }
        },
        {
            RuleOp::Ge,
            [](const QVariant& f, const QVariant& w)
            {
                return compareValues(f, w) >= 0;
            }
        },
        {
            RuleOp::VersionGe,
            [](const QVariant& f, const QVariant& w)
            {
                return versionCheck(f, w, true);
            }
        },
        {
            RuleOp::VersionLt,
            [](const QVariant& f, const QVariant& w)
            {
                return versionCheck(f, w, false);
            }
        },
        {
            RuleOp::VersionGt,
            [](const QVariant& f, const QVariant& w)
            {
                const auto pred = [](int c)
                {
                    return c > 0;
                };

                return versionCompare(f, w, pred);
            }
        },
        {
            RuleOp::VersionLe,
            [](const QVariant& f, const QVariant& w)
            {
                const auto pred = [](int c)
                {
                    return c <= 0;
                };

                return versionCompare(f, w, pred);
            }
        },
        {
            RuleOp::Contains,
            [](const QVariant& f, const QVariant& w)
            {
                return f.toString().contains(w.toString(), Qt::CaseInsensitive);
            }
        },
        {
            RuleOp::StartsWith,
            [](const QVariant& f, const QVariant& w)
            {
                return f.toString().startsWith(w.toString(), Qt::CaseInsensitive);
            }
        },
    };

    return table;
}

QString wantText(const Condition& r)
{
    switch (r.op)
    {
    case RuleOp::Eq:
        return QStringLiteral("= %1").arg(r.value.toString());
    case RuleOp::Ne:
        return QStringLiteral("not %1").arg(r.value.toString());
    case RuleOp::Lt:
        return QStringLiteral("< %1").arg(r.value.toString());
    case RuleOp::Le:
        return QStringLiteral("<= %1").arg(r.value.toString());
    case RuleOp::Gt:
        return QStringLiteral("> %1").arg(r.value.toString());
    case RuleOp::Ge:
        return QStringLiteral(">= %1").arg(r.value.toString());
    case RuleOp::VersionGe:
        return QStringLiteral("version >= %1").arg(r.value.toString());
    case RuleOp::VersionLt:
        return QStringLiteral("version < %1").arg(r.value.toString());
    case RuleOp::VersionGt:
        return QStringLiteral("version > %1").arg(r.value.toString());
    case RuleOp::VersionLe:
        return QStringLiteral("version <= %1").arg(r.value.toString());
    case RuleOp::Contains:
        return QStringLiteral("containing %1").arg(r.value.toString());
    case RuleOp::StartsWith:
        return QStringLiteral("starting with %1").arg(r.value.toString());
    case RuleOp::Present:
        return QStringLiteral("reported");
    case RuleOp::Absent:
        return QStringLiteral("not reported");
    }

    return {};
}

bool passes(const Condition& r, bool has, const QVariant& fact)
{
    if (r.op == RuleOp::Present)
    {
        return has;
    }

    if (r.op == RuleOp::Absent)
    {
        return !has;
    }

    return checks().at(r.op)(fact, r.value);
}

std::pair<fleet::Verdict, QString> evaluate(const Condition& c, const QVariantMap& facts)
{
    const bool has = facts.contains(c.fact);

    const bool absenceRule = c.op == RuleOp::Absent || c.op == RuleOp::Present;
    if (!has && !absenceRule)
    {
        return { fleet::Verdict::Unknown, QStringLiteral("%1 not reported").arg(c.fact) };
    }

    const QVariant fact = facts.value(c.fact);
    const auto pass = passes(c, has, fact) ? fleet::Verdict::Pass : fleet::Verdict::Fail;
    return
    {
        pass, has ? QStringLiteral("%1 = %2 (needs %3)").arg(c.fact, fact.toString(), wantText(c))
                  : QStringLiteral("%1 not reported (needs %2)").arg(c.fact, wantText(c))
    };
}

} // namespace old

namespace
{

// JSON literals, as facts arrive from agents and values from rule documents.
const char* const kValues[] =
{
    R"("12")",
    R"(" 12 ")",
    R"("+12")",
    R"("1e3")",
    R"("12abc")",
    R"("")",
    R"("inf")",
    R"("nan")",
    R"("0x10")",
    R"("14.2")",
    R"("14.10")",
    R"("1.4.0")",
    R"("1.10.0")",
    R"("2.0.0-beta.1")",
    R"("abc")",
    R"("ABC")",
    R"("Über")",
    R"("über")",
    R"("｡")",
    R"("😀")",
    R"("Ａ")",
    R"("true")",
    R"("false")",
    "\"\u00A012\"",
    "\"12\u3000\"",
    "\"\u2028"
    "12\"",
    R"("10")",
    R"("-5")",
    R"("ubuntu 22.04")",
    "10",
    "10.5",
    "0.1",
    "1e15",
    "1e16",
    "-0",
    "0",
    "-5",
    "12",
    "1234567.25",
    "1e-7",
    "true",
    "false",
    "null",
};

const fleet::RuleOp kOps[] =
{
    fleet::RuleOp::Eq, fleet::RuleOp::Ne, fleet::RuleOp::Lt, fleet::RuleOp::Le, fleet::RuleOp::Gt, fleet::RuleOp::Ge,
    fleet::RuleOp::VersionGe, fleet::RuleOp::VersionLt, fleet::RuleOp::VersionGt, fleet::RuleOp::VersionLe,
    fleet::RuleOp::Present, fleet::RuleOp::Absent, fleet::RuleOp::Contains, fleet::RuleOp::StartsWith,
};

QVariant qtValue(const char* literal)
{
    return QJsonDocument::fromJson(QByteArray("[") + literal + "]").array().at(0).toVariant();
}

base::Json stdValue(const char* literal)
{
    return (*base::Json::parse(std::string("[") + literal + "]"))[0];
}

// Accepted on purpose (listed in the commit that ported the engine). Anything else that differs fails the test.
bool acceptedDifference(const char* fact, const char* want, fleet::RuleOp op)
{
    const auto nonAscii = [](const char* s)
    {
        for (; *s; ++s)
        {
            if (static_cast<unsigned char>(*s) >= 0x80)
            {
                return true;
            }
        }

        return false;
    };

    const bool textOp = op == fleet::RuleOp::Contains || op == fleet::RuleOp::StartsWith;
    const bool orderOp =
        op == fleet::RuleOp::Lt || op == fleet::RuleOp::Le || op == fleet::RuleOp::Gt || op == fleet::RuleOp::Ge;

    // 1. contains/startswith ignore case for ASCII letters only; Qt also folded other letters (Ü/ü).
    if (textOp && nonAscii(fact) && nonAscii(want))
    {
        return true;
    }

    // 2. Text order is by UTF-8 bytes (= code points); Qt compared UTF-16 units, which puts U+E000..U+FFFF after emoji.
    if (orderOp && nonAscii(fact) && nonAscii(want))
    {
        return true;
    }

    // 3. A null fact against an empty text value; the rule parser refuses empty text values, so no rule reaches it.
    if (textOp && std::string_view(fact) == "null" && std::string_view(want) == R"("")")
    {
        return true;
    }

    return false;
}

}

class TstRuleParity : public QObject
{
public:
    void everyOperatorAgreesWithTheQtEngine()
    {
        int checked = 0;
        QStringList mismatches;

        for (const char* fact : kValues)
        {
            for (const char* want : kValues)
            {
                for (const fleet::RuleOp op : kOps)
                {
                    old::Condition oc
                    {
                        "f",
                        op,
                        qtValue(want)
                    };

                    const auto [ov, oe] = old::evaluate(oc, QVariantMap{ { "f", qtValue(fact) } });

                    fleet::Condition nc
                    {
                        "f",
                        op,
                        stdValue(want)
                    };

                    base::Json facts;
                    facts.set("f", stdValue(fact));
                    const fleet::Finding nf = fleet::RuleEngine::evaluateCondition(nc, facts);
                    ++checked;

                    if (ov == nf.verdict && oe == QString::fromStdString(nf.evidence))
                    {
                        continue;
                    }

                    if (acceptedDifference(fact, want, op))
                    {
                        continue;
                    }

                    mismatches << QStringLiteral("%1 %2 %3: qt %4 \"%5\" / std %6 \"%7\"")
                                      .arg(QString::fromUtf8(fact),
                                           QString::fromStdString(fleet::RuleParser::opName(op)),
                                           QString::fromUtf8(want))
                                      .arg(int(ov))
                                      .arg(oe)
                                      .arg(int(nf.verdict))
                                      .arg(QString::fromStdString(nf.evidence));
                }
            }
        }

        for (const QString& m : mismatches.mid(0, 60))
        {
            qWarning().noquote() << m;
        }

        REQUIRE_MESSAGE(mismatches.isEmpty(),
                        qPrintable(QStringLiteral("%1 of %2 differ").arg(mismatches.size()).arg(checked)));
    }

    void anUnreportedFactIsUnknownInBoth()
    {
        for (const fleet::RuleOp op : kOps)
        {
            const auto [ov, oe] = old::evaluate({ "f", op, QVariant("1") }, {});
            const fleet::Finding nf =
                fleet::RuleEngine::evaluateCondition({ "f", op, base::Json("1") }, base::Json(base::Json::Object{}));
            UPDRAFT_COMPARE(int(nf.verdict), int(ov));
            UPDRAFT_COMPARE(QString::fromStdString(nf.evidence), oe);
        }
    }
};

UPDRAFT_CASE(TstRuleParity, everyOperatorAgreesWithTheQtEngine)
UPDRAFT_CASE(TstRuleParity, anUnreportedFactIsUnknownInBoth)
