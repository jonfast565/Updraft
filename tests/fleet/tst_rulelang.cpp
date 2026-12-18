// The rule language: strict parsing with positions, the type/operator matrix from the schema, printing that round-trips,
// evaluation of and/or/not with Unknown, and the generated reference doc staying in step with the schema.
#include "updraft/fleet/RuleCompletion.h"
#include "updraft/core/QtJson.h"
#include "updraft/fleet/RuleEngine.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleSchema.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QtTest>

using namespace updraft::fleet;

// Qt-side helpers for the std rule API.
[[maybe_unused]] static updraft::base::Json F(const QVariantMap &m) { return updraft::QtJson::fromQt(QJsonObject::fromVariantMap(m)); }
[[maybe_unused]] static std::optional<updraft::fleet::ComplianceRule> fromQ(const QJsonObject &o, QString *why = nullptr)
{
    std::string w;
    auto r = updraft::fleet::RuleParser::fromJson(updraft::QtJson::fromQt(o), &w);
    if (why) *why = QString::fromStdString(w);
    return r;
}
[[maybe_unused]] static QJsonObject toQ(const updraft::fleet::ComplianceRule &r) { return updraft::QtJson::toQt(updraft::fleet::RuleParser::toJson(r)).toObject(); }

// The test speaks Qt; these wrap the std rule-language API (UTF-8 text, UTF-16 positions) without changing what it checks.
struct Diag { int offset = 0, length = 0, line = 1, column = 1; QString message; };
struct Tok { Token::Kind kind; int offset, length; QString text; };
struct Parsed {
    QList<ComplianceRule> rules;
    QList<Diag> errors;
    bool ok() const { return errors.isEmpty(); }
};
struct Compl { QStringList items; int prefixLength = 0; };
class Lang {
public:
    static Diag diag(const Diagnostic &d) { return {d.offset, d.length, d.line, d.column, QString::fromStdString(d.message)}; }
    static Parsed parse(const QString &t)
    {
        const auto r = RuleLanguage::parse(t.toStdString());
        Parsed p;
        p.rules = QList<ComplianceRule>(r.rules.begin(), r.rules.end());
        for (const Diagnostic &d : r.errors) p.errors << diag(d);
        return p;
    }
    static QList<Tok> tokenize(const QString &t)
    {
        QList<Tok> out;
        for (const Token &k : RuleLanguage::tokenize(t.toStdString())) out << Tok{k.kind, k.offset, k.length, QString::fromStdString(k.text)};
        return out;
    }
    static QString print(const QList<ComplianceRule> &rules, QStringList *unwritable = nullptr)
    {
        std::vector<std::string> skipped;
        const std::string s = RuleLanguage::print(std::vector<ComplianceRule>(rules.begin(), rules.end()), &skipped);
        if (unwritable) for (const auto &id : skipped) *unwritable << QString::fromStdString(id);
        return QString::fromStdString(s);
    }
    static std::optional<QString> printRule(const ComplianceRule &r)
    {
        const auto s = RuleLanguage::printRule(r);
        return s ? std::optional<QString>(QString::fromStdString(*s)) : std::nullopt;
    }
    static Compl complete(const QString &before)
    {
        const Completion c = RuleCompletion::at(before.toStdString());
        Compl out;
        for (const auto &i : c.items) out.items << QString::fromStdString(i);
        out.prefixLength = c.prefixLength;
        return out;
    }
    static QString markdown() { return QString::fromStdString(RuleSchema::markdown()); }
    static QStringList keywords() { QStringList l; for (const auto &k : RuleSchema::keywords()) l << QString::fromStdString(k); return l; }
    static bool allows(FieldType t, const QString &op) { return RuleSchema::allows(t, op.toStdString()); }
};

namespace {
QJsonObject json(const QString &text)
{
    const auto r = Lang::parse(text);
    return r.rules.size() == 1 ? toQ(r.rules.first()) : QJsonObject{{"error", r.errors.isEmpty() ? QString("not one rule") : r.errors.first().message}};
}
Diag firstError(const QString &text)
{
    const auto r = Lang::parse(text);
    return r.errors.isEmpty() ? Diag{-1, 0, 0, 0, "no error"} : r.errors.first();
}
}

class TstRuleLang : public QObject {
    Q_OBJECT
private slots:
    void parsesEachFieldTypeIntoTheSameJsonTheFormUses()
    {
        QCOMPARE(json("rule disk \"10 GB free\": disk.free >= 10 GB"),
                 (QJsonObject{{"id", "disk"}, {"title", "10 GB free"}, {"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 10.0}}));
        QCOMPARE(json("rule d: disk.free < 512 MB").value("value").toDouble(), 0.5);
        QCOMPARE(json("rule d: disk.free > 1 TB").value("value").toDouble(), 1024.0);
        QCOMPARE(json("rule d: disk.free > 10GB").value("value").toDouble(), 10.0);                  // unit may touch the number
        QCOMPARE(json("rule u: agent.uptime > 1 d").value("value").toDouble(), 86400.0);              // reported in seconds
        QCOMPARE(json("rule c: agent.check_interval <= 2 h").value("value").toDouble(), 120.0);       // reported in minutes
        QCOMPARE(json("rule v: agent.version >= 1.2.0").value("op").toString(), QString("version_ge"));
        QCOMPARE(json("rule v: agent.version > 1.2.0-beta.1").value("op").toString(), QString("version_gt"));
        QCOMPARE(json("rule v: agent.version <= 1.2.0").value("op").toString(), QString("version_le"));
        QCOMPARE(json("rule v: product.acme-app.installed < 2.0.0").value("fact").toString(), QString("product.acme-app.installed"));
        QCOMPARE(json("rule t: os.version contains \"macOS\"").value("op").toString(), QString("contains"));
        QCOMPARE(json("rule t: machine.platform == \"macos-arm64\"").value("fact").toString(), QString("platform"));
        QCOMPARE(json("rule n: reports.queued < 50").value("value").toDouble(), 50.0);
        QCOMPARE(json("rule e: product.acme.ready exists").value("op").toString(), QString("present"));
        QCOMPARE(json("rule e: os.kernel missing").value("op").toString(), QString("absent"));
        QCOMPARE(json("rule g \"Lab\" for group \"lab\": disk.free > 1 GB").value("host_group").toString(), QString("lab"));
        QCOMPARE(json("# comment\nrule c: disk.free > 1 GB  # trailing\n").value("id").toString(), QString("c"));
    }

    void combinatorsBuildOneTreeWithUsualPrecedence()
    {
        const QJsonObject o = json("rule r: disk.free > 1 GB and agent.version >= 1.0.0 or not os.kernel exists");
        const QJsonArray any = o.value("expr").toObject().value("any").toArray();
        QCOMPARE(any.size(), 2);
        QCOMPARE(any[0].toObject().value("all").toArray().size(), 2);              // and binds tighter than or
        QVERIFY(any[1].toObject().contains("not"));
        const QJsonObject p = json("rule r: disk.free > 1 GB and (agent.version >= 1.0.0 or os.kernel exists)");
        QVERIFY(p.value("expr").toObject().value("all").toArray()[1].toObject().contains("any"));
    }

    void everyFieldAcceptsExactlyItsOperators()
    {
        const QStringList all{"==", "!=", "<", "<=", ">", ">=", "contains", "startswith"};
        const QMap<FieldType, QString> sample{{FieldType::Text, "\"x\""}, {FieldType::Number, "1"}, {FieldType::Bool, "true"}, {FieldType::Version, "1.0.0"}, {FieldType::Size, "1 GB"}, {FieldType::Duration, "1 s"}};
        int checked = 0;
        for (const ObjectDef &o : RuleSchema::objects())
            for (const FieldDef &f : o.fields) {
                const QString path = o.keyed ? QString("%1.x.%2").arg(o.name, f.name) : QString("%1.%2").arg(o.name, f.name);
                for (const QString &op : all) {
                    const auto r = Lang::parse(QString("rule r: %1 %2 %3").arg(path, op, sample[f.type]));
                    QCOMPARE(r.ok(), Lang::allows(f.type, op));
                    if (!r.ok()) QVERIFY2(r.errors.first().message.contains("does not apply"), qPrintable(path + " " + op + ": " + r.errors.first().message));
                    ++checked;
                }
                QVERIFY(Lang::parse(QString("rule r: %1 exists").arg(path)).ok());
                QVERIFY(Lang::parse(QString("rule r: %1 missing").arg(path)).ok());
            }
        QVERIFY(checked > 60);
    }

    void errorsNameTheProblemAndWhereItIs()
    {
        struct Case { QString text; int line, column; QString needle; };
        const QList<Case> cases = {
            {"rule r: dsk.free > 1 GB", 1, 9, "did you mean 'disk'"},
            {"rule r: disk.fre > 1 GB", 1, 9, "did you mean 'free'"},
            {"rule r: disk > 1 GB", 1, 9, "is not a field"},
            {"rule r: product.free > 1", 1, 9, "needs a name"},
            {"rule r: disk.free >= 10", 1, 24, "expected a unit"},
            {"rule r: disk.free >= 10 parsecs", 1, 25, "expected a unit"},
            {"rule r: disk.free >= \"10 GB\"", 1, 22, "expected a size such as 10 GB"},
            {"rule r: os.version > \"a\"", 1, 20, "does not apply to text"},
            {"rule r: os.version == 5", 1, 23, "text is written in quotes"},
            {"rule r: agent.version >= 1.2", 1, 26, "expected a version like 1.2.0"},
            {"rule r: agent.version >= v1.2.0", 1, 26, "expected a version"},
            {"rule r: agent.version = 1.2.0", 1, 23, "use == to compare"},
            {"rule r: agent.version != 1.2.0 &", 1, 32, "unexpected character"},
            {"rule r: disk.free > 1 GB and", 1, 29, "expected a field"},
            {"rule r: (disk.free > 1 GB", 1, 26, "expected ')'"},
            {"rule r: disk.free > 1 GB )", 1, 26, "expected 'and', 'or'"},
            {"rule r disk.free > 1 GB", 1, 8, "expected ':'"},
            {"rule: disk.free > 1 GB", 1, 5, "needs an id"},
            {"rule R: disk.free > 1 GB", 1, 6, "needs an id"},
            {"rule r \"\": disk.free > 1 GB", 1, 8, "title"},
            {"rule r \"a: disk.free > 1 GB", 1, 8, "closing quote"},
            {"rule r for lab: disk.free > 1 GB", 1, 12, "expected 'group'"},
            {"rule r: os.version contains \"\"", 1, 29, "needs some text"},
            {"disk.free > 1 GB", 1, 1, "expected 'rule'"},
            {"rule a: disk.free > 1 GB\nrule a: disk.free > 2 GB", 2, 6, "already a rule 'a'"},
            {"rule a: disk.free > 1 GB\nrule b: disk.free >", 2, 20, "expected a size"},
            {"rule r: agent.uptime > 1 GB", 1, 26, "expected a unit (s, m, h, d)"},
            {"rule r: disk.free > 1 GB and not", 1, 33, "expected a field"},
        };
        for (const Case &c : cases) {
            const Diag d = firstError(c.text);
            QVERIFY2(d.offset >= 0, qPrintable("no error for: " + c.text));
            QVERIFY2(d.message.contains(c.needle), qPrintable(c.text + " -> " + d.message));
            QCOMPARE(d.line, c.line);
            QVERIFY2(d.column == c.column, qPrintable(QString("%1 -> column %2, wanted %3 (%4)").arg(c.text).arg(d.column).arg(c.column).arg(d.message)));
        }
    }

    void allOrNothingAndEveryBadRuleIsReported()
    {
        const auto r = Lang::parse("rule a: disk.free > 1 GB\nrule b: disk.fre > 1 GB\nrule c: nope.x == 1\nrule d: disk.free > 2 GB");
        QVERIFY(!r.ok());
        QVERIFY(r.rules.isEmpty());          // one bad rule withholds the file
        QCOMPARE(r.errors.size(), 2);        // but the parser carries on to report the next one
        QCOMPARE(r.errors[0].line, 2);
        QCOMPARE(r.errors[1].line, 3);
        QVERIFY(Lang::parse("").ok());
        QVERIFY(Lang::parse("# nothing here\n").rules.isEmpty());
    }

    void limitsHold()
    {
        QVERIFY(!Lang::parse(QString("rule r: ") + QString(100, '(') + "disk.free > 1 GB" + QString(100, ')')).ok());
        QString many = "rule r: disk.free > 1 GB";
        for (int i = 0; i < 40; ++i) many += " and disk.free > 1 GB";
        QCOMPARE(firstError(many).message, QString("rule has too many conditions"));
        QString rules;
        for (int i = 0; i < 201; ++i) rules += QString("rule r%1: disk.free > 1 GB\n").arg(i);
        QVERIFY(firstError(rules).message.contains("more than 200 rules"));
        QVERIFY(!Lang::parse(QString(70000, ' ')).ok());
        QVERIFY(!Lang::parse(QString("rule r: os.version == \"%1\"").arg(QString(201, 'a'))).ok());
    }

    void printingRoundTripsThroughTheParser()
    {
        const QStringList texts = {
            "rule disk \"10 GB free\": disk.free >= 10 GB",
            "rule half: disk.free > 512 MB",
            "rule up: agent.uptime >= 1 d",
            "rule up2: agent.uptime < 90 s",
            "rule iv: agent.check_interval <= 90 m",
            "rule v \"Agent is current\" for group \"lab\": agent.version >= 1.2.0 and not os.kernel startswith \"20.\"",
            "rule o: (disk.free > 1 GB or reports.queued < 5) and product.acme-app.installed >= 2.0.0-rc.1",
            "rule q: os.version == \"a \\\"quoted\\\" \\\\ name\"",
            "rule n: not not product.x.ready exists",
            "rule x: not (disk.free > 1 GB and os.kernel missing)",
        };
        for (const QString &t : texts) {
            const auto first = Lang::parse(t);
            QVERIFY2(first.ok(), qPrintable(t + ": " + (first.errors.isEmpty() ? QString() : first.errors.first().message)));
            const QString printed = Lang::print(first.rules);
            QCOMPARE(printed.trimmed(), t);                                        // canonical text prints as itself
            const auto again = Lang::parse(printed);
            QVERIFY(again.ok());
            QCOMPARE(toQ(again.rules.first()), toQ(first.rules.first()));
        }
        // JSON -> text -> JSON for a rule the form made
        QString why;
        const auto form = fromQ({{"id", "f"}, {"title", "F"}, {"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 10}}, &why);
        QVERIFY2(form, qPrintable(why));
        const auto back = Lang::parse(*Lang::printRule(*form));
        QVERIFY(back.ok());
        QCOMPARE(toQ(back.rules.first()).value("value").toDouble(), 10.0);
        // a rule about a fact the language has no name for stays JSON-only
        const auto odd = fromQ({{"id", "o"}, {"title", "O"}, {"fact", "custom.thing"}, {"op", "eq"}, {"value", "x"}});
        QVERIFY(odd);
        QVERIFY(!Lang::printRule(*odd));
        QStringList skipped;
        Lang::print({*odd}, &skipped);
        QCOMPARE(skipped, QStringList{"o"});
    }

    void mutatedTextNeverCrashesAndAcceptedTextAlwaysRoundTrips()
    {
        const QString seed = "rule a \"T\" for group \"lab\": disk.free >= 10 GB and (agent.version < 2.0.0 or not os.version contains \"x\")\n# c\nrule b: product.p.ready exists";
        const QString alphabet = "ab1.:\"()<>=! #\n-_GBdsmxX\\";
        QRandomGenerator rng(1234);
        int accepted = 0;
        for (int i = 0; i < 4000; ++i) {
            QString t = seed;
            for (int k = rng.bounded(1, 4); k > 0; --k) {
                const int at = rng.bounded(int(t.size() + 1));
                switch (rng.bounded(3)) {
                case 0: t.insert(at, alphabet[rng.bounded(alphabet.size())]); break;
                case 1: if (at < t.size()) t.remove(at, 1); break;
                default: if (at < t.size()) t[at] = alphabet[rng.bounded(alphabet.size())]; break;
                }
            }
            const auto r = Lang::parse(t);
            for (const Diag &d : r.errors) { QVERIFY(d.offset >= 0 && d.offset <= t.size()); QVERIFY(d.line >= 1 && d.column >= 1); }
            if (!r.ok()) { QVERIFY(r.rules.isEmpty()); continue; }
            ++accepted;
            const auto again = Lang::parse(Lang::print(r.rules));
            QVERIFY2(again.ok(), qPrintable(t));
            QCOMPARE(again.rules.size(), r.rules.size());
            for (int j = 0; j < r.rules.size(); ++j) QCOMPARE(toQ(again.rules[j]), toQ(r.rules[j]));
        }
        QVERIFY(accepted > 20);   // the mutations do reach valid text, so the round-trip check ran
    }

    void evaluationUsesThreeValuedLogic()
    {
        const auto rule = [](const QString &text) { const auto r = Lang::parse(text); Q_ASSERT(r.ok()); return r.rules.first(); };
        const QVariantMap facts{{"disk.free_gb", 3.0}, {"agent.version", "1.4.0"}, {"os.version", "macOS 27.2"}};
        const auto verdict = [&](const QString &text) { return RuleEngine::evaluate(rule(text), F(facts), {}).verdict; };
        QCOMPARE(verdict("rule r: disk.free >= 10 GB"), Verdict::Fail);
        QCOMPARE(verdict("rule r: disk.free >= 1 GB and agent.version >= 1.4.0"), Verdict::Pass);
        QCOMPARE(verdict("rule r: disk.free >= 10 GB or agent.version >= 1.4.0"), Verdict::Pass);
        QCOMPARE(verdict("rule r: not disk.free >= 10 GB"), Verdict::Pass);
        QCOMPARE(verdict("rule r: agent.version > 1.4.0"), Verdict::Fail);
        QCOMPARE(verdict("rule r: agent.version <= 1.4.0"), Verdict::Pass);
        QCOMPARE(verdict("rule r: os.version contains \"macos\""), Verdict::Pass);       // text search ignores case
        QCOMPARE(verdict("rule r: os.version startswith \"Windows\""), Verdict::Fail);
        QCOMPARE(verdict("rule r: os.kernel == \"x\""), Verdict::Unknown);                // never reported
        QCOMPARE(verdict("rule r: os.kernel == \"x\" and disk.free >= 10 GB"), Verdict::Fail);      // a Fail decides "and"
        QCOMPARE(verdict("rule r: os.kernel == \"x\" and disk.free >= 1 GB"), Verdict::Unknown);
        QCOMPARE(verdict("rule r: os.kernel == \"x\" or disk.free >= 1 GB"), Verdict::Pass);        // a Pass decides "or"
        QCOMPARE(verdict("rule r: os.kernel == \"x\" or disk.free >= 10 GB"), Verdict::Unknown);
        QCOMPARE(verdict("rule r: not os.kernel == \"x\""), Verdict::Unknown);
        QCOMPARE(verdict("rule r: os.kernel missing"), Verdict::Pass);
        QCOMPARE(RuleEngine::evaluate(rule("rule r for group \"lab\": disk.free >= 1 GB"), F(facts), {"office"}).verdict, Verdict::NotApplicable);
        const Finding f = RuleEngine::evaluate(rule("rule r: disk.free >= 10 GB and agent.version >= 9.0.0"), F(facts), {});
        QVERIFY(QString::fromStdString(f.evidence).contains("disk.free_gb = 3") && QString::fromStdString(f.evidence).contains("agent.version = 1.4.0"));
    }

    void jsonFormValidatesTrees()
    {
        const QJsonObject leaf{{"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 1}};
        QVERIFY(fromQ({{"id", "t"}, {"title", "T"}, {"expr", QJsonObject{{"all", QJsonArray{leaf, leaf}}}}}));
        QVERIFY(!fromQ({{"id", "t"}, {"title", "T"}, {"expr", QJsonObject{{"all", QJsonArray{leaf}}}}}));                     // one-armed
        QVERIFY(!fromQ({{"id", "t"}, {"title", "T"}, {"expr", QJsonObject{{"all", QJsonArray{leaf, leaf}}, {"any", QJsonArray{leaf, leaf}}}}}));
        QVERIFY(!fromQ({{"id", "t"}, {"title", "T"}, {"expr", QJsonObject{{"fact", "x y"}, {"op", "eq"}, {"value", 1}}}}));      // leaf checked too
        QVERIFY(!fromQ({{"id", "t"}, {"title", "T"}, {"fact", "os.version"}, {"op", "contains"}, {"value", ""}}));
        QJsonObject deep = leaf;
        for (int i = 0; i < 12; ++i) deep = QJsonObject{{"not", deep}};
        QVERIFY(!fromQ({{"id", "t"}, {"title", "T"}, {"expr", deep}}));
    }

    // Positions after non-ASCII text: the editor highlights and replaces by these, so they must land on the right characters.
    void positionsSurviveNonAsciiText()
    {
        const QString text = QString::fromUtf8("rule a \"Über 😀 café\": dsk.free >= 1 GB");
        const Diag d = firstError(text);
        QCOMPARE(text.mid(d.offset, d.length), QString("dsk.free"));
        QCOMPARE(d.line, 1);
        QCOMPARE(d.column, 24);                  // UTF-16 units, as the editor counts them: the emoji is two
        const auto tokens = Lang::tokenize(text);
        QVERIFY(tokens.size() > 3);
        QCOMPARE(text.mid(tokens[2].offset, tokens[2].length), QString::fromUtf8("\"Über 😀 café\""));
        QCOMPARE(tokens[2].text, QString::fromUtf8("Über 😀 café"));
        const QString partial = QString::fromUtf8("rule a \"Ü😀\": disk.fr");
        const Compl c = Lang::complete(partial);
        QCOMPARE(c.prefixLength, 7);
        QCOMPARE(partial.right(c.prefixLength), QString("disk.fr"));
        QVERIFY(c.items.contains("disk.free"));
        const QString second = QString::fromUtf8("rule a \"é\": disk.free >= 1 GB\nrule b \"😀\": x");
        QCOMPARE(firstError(second).line, 2);
        QCOMPARE(firstError(second).column, 14);
    }

    // Digits outside ASCII used to stop the lexer from advancing (an endless loop); they are now an ordinary error.
    // A character outside the BMP is one error spanning both of its UTF-16 units.
    void nonAsciiDigitsAndEmojiAreSingleErrors()
    {
        const QString digit = QString::fromUtf8("rule a: reports.queued >= \u0663");
        const auto r = Lang::parse(digit);
        QCOMPARE(r.errors.size(), 1);
        QCOMPARE(digit.mid(r.errors.first().offset, r.errors.first().length), QString::fromUtf8("\u0663"));
        const QString emoji = QString::fromUtf8("rule a: 😀");
        const auto e = Lang::parse(emoji);
        QCOMPARE(e.errors.size(), 1);
        QCOMPARE(emoji.mid(e.errors.first().offset, e.errors.first().length), QString::fromUtf8("😀"));
        QCOMPARE(e.errors.first().message, QString::fromUtf8("unexpected character '😀'"));
    }

    void completionFollowsTheGrammarAndTheFieldType()
    {
        const auto at = [](const QString &t) { return Lang::complete(t).items; };
        QCOMPARE(at(""), QStringList{"rule"});
        QVERIFY(at("rule r: ").contains("disk."));
        QVERIFY(at("rule r: ").contains("not"));
        QCOMPARE(at("rule r: di"), QStringList{"disk."});
        QCOMPARE(at("rule r: disk."), QStringList{"disk.free"});
        QCOMPARE(at("rule r: product."), QStringList{});                                  // the product name is free text
        QCOMPARE(at("rule r: product.acme."), (QStringList{"product.acme.installed", "product.acme.channel", "product.acme.ready"}));
        QCOMPARE(at("rule r: os.version "), (QStringList{"==", "!=", "contains", "startswith", "exists", "missing"}));
        QCOMPARE(at("rule r: disk.free "), (QStringList{"==", "!=", "<", "<=", ">", ">=", "exists", "missing"}));
        QCOMPARE(at("rule r: disk.free >= "), QStringList{});                              // a number goes here
        QCOMPARE(at("rule r: disk.free >= 10 "), (QStringList{"B", "KB", "MB", "GB", "TB"}));
        QCOMPARE(at("rule r: agent.uptime > 1 "), (QStringList{"s", "m", "h", "d"}));
        QCOMPARE(at("rule r: disk.free >= 10 G"), (QStringList{"GB"}));
        QCOMPARE(at("rule r: disk.free >= 10 GB "), (QStringList{"and", "or", "rule"}));
        QCOMPARE(at("rule r: os.kernel exists a"), (QStringList{"and"}));
        QCOMPARE(at("rule r: disk.free >= 10 GB and "), at("rule r: "));
        QCOMPARE(at("rule r: os.version == \"x"), QStringList{});                          // inside a string
        QCOMPARE(at("rule r "), QStringList{"for"});
        QCOMPARE(at("rule r \"t\" for "), QStringList{"group"});
        QCOMPARE(at("rule a: os.kernel exists\nrule b: d"), QStringList{"disk."});          // a second rule starts fresh
        QCOMPARE(Lang::complete("rule r: di").prefixLength, 2);
    }

    void referenceDocIsGeneratedFromTheSchema()
    {
        QFile f(QStringLiteral(RULE_DOC_PATH));
        QVERIFY2(f.open(QIODevice::ReadOnly), "docs/rule-language.md is missing");
        const QString doc = QString::fromUtf8(f.readAll());
        QVERIFY2(doc.contains(Lang::markdown()), "docs/rule-language.md is out of date: regenerate its reference table from Lang::markdown()");
        for (const QString &kw : Lang::keywords()) QVERIFY2(doc.contains('`' + kw + '`'), qPrintable("keyword not documented: " + kw));
    }
};

QTEST_APPLESS_MAIN(TstRuleLang)
#include "tst_rulelang.moc"
