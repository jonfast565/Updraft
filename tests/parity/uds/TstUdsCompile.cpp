#include "../../gui/support/QtKeys.h"
#include "../../gui/support/QtTestUtil.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/Regex.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/CompileResult.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtCore>
#include <QObject>

using namespace updraft::uds;

namespace reference
{

// validateField as it was in Qt types, kept to check the std version against.
bool validateField(const FieldIR& f, const QString& value, QString* normalized, QString* why)
{
    auto fail = [&](const QString& m)
    {
        if (why)
        {
            *why = m;
        }

        return false;
    };

    const QString kind = QString::fromStdString(f.kind);
    QStringList options;

    for (const auto& o : f.options)
    {
        options << QString::fromStdString(o);
    }

    const QString pattern = QString::fromStdString(f.pattern);
    QString text = value;

    if (kind == u"check")
    {
        const QString lower = text.trimmed().toLower();
        const bool on = lower == u"1" || lower == u"true" || lower == u"yes" || lower == u"on";

        const bool off = lower.isEmpty() || lower == u"0" || lower == u"false" || lower == u"no" || lower == u"off";
        if (!on && !off)
        {
            return fail(QStringLiteral("'%1' is not a yes/no value").arg(value));
        }

        if (f.required && !on)
        {
            return fail(QStringLiteral("must be ticked"));
        }

        if (normalized)
        {
            *normalized = on ? QStringLiteral("1") : QStringLiteral("0");
        }

        return true;
    }

    for (const QChar c : text)
    {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f)
        {
            return fail(QStringLiteral("contains a control character"));
        }
    }

    if (f.required && text.trimmed().isEmpty())
    {
        return fail(QStringLiteral("is required"));
    }

    if ((kind == u"combo" || kind == u"radio") && !(text.isEmpty() && !f.required) && !options.contains(text))
    {
        return fail(QStringLiteral("'%1' is not one of: %2").arg(text, options.join(u", ")));
    }

    if (!pattern.isEmpty() && !text.isEmpty())
    {
        const auto re = updraft::base::Regex::compile(pattern.toStdString());
        if (!re || !re->matchesWhole(text.toStdString()))
        {
            return fail(QStringLiteral("'%1' does not match %2").arg(text, pattern));
        }
    }

    if (normalized)
    {
        *normalized = text;
    }

    return true;
}

} // namespace reference

class TstUdsCompile : public QObject
{
public:
    void validateFieldMatchesQt()
    {
        // pieces chosen for the edges: Unicode spaces (trimmed by both), letters whose case mapping reaches ASCII
        // (Kelvin sign, dotted I), full-width letters, control characters, '%1' (Qt's arg placeholder)
        const QStringList bits =
        {
            "on", "OFF", "Yes", "no", "true", "1", "0", " ", "\t", "\u00a0", "\u2003", "\u0085", "\u212a", "\u0130",
            "\uff2f\uff2e", "\n", "\x7f", "\x01", "a", "b", "a|b", "80", "x y", "\u00e9", "%1", "$"
        };

        const std::vector<std::vector<std::string>> optionSets =
        {
            {},
            { "a", "b" },
            { "a", "80", "\u00e9" },
            { "x y", " " }
        };

        const std::vector<std::string> patterns = { "", "[0-9]+", "a.*", "\\p{L}+", "(?i)on" };
        const std::vector<std::string> kinds = { "text", "check", "dir", "combo", "radio" };
        QRandomGenerator rng(20261219);
        for (int i = 0; i < 40000; ++i)
        {
            FieldIR f;
            f.kind = kinds[rng.bounded(int(kinds.size()))];
            f.required = rng.bounded(2);
            f.options = optionSets[rng.bounded(int(optionSets.size()))];
            f.pattern = patterns[rng.bounded(int(patterns.size()))];
            QString value;

            for (int n = rng.bounded(4); n > 0; --n)
            {
                value += bits[rng.bounded(int(bits.size()))];
            }

            QString qn;
            QString qw;
            std::string sn;
            std::string sw;
            const bool want = reference::validateField(f, value, &qn, &qw);
            const bool got = validateField(f, value.toStdString(), &sn, &sw);
            const QString ctx = QStringLiteral("%1 '%2'").arg(QString::fromStdString(f.kind), value);

            REQUIRE_MESSAGE(got == want, qPrintable(ctx));

            if (want)
            {
                REQUIRE_MESSAGE(QString::fromStdString(sn) == qn, qPrintable(ctx));
            }
            else
            {
                REQUIRE_MESSAGE(QString::fromStdString(sw) == qw,
                                qPrintable(ctx + " " + qw + " vs " + QString::fromStdString(sw)));
            }
        }
    }
};

UPDRAFT_CASE(TstUdsCompile, validateFieldMatchesQt)
