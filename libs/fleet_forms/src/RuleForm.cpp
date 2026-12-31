#include "updraft/fleet_forms/RuleForm.h"

#include "updraft/base/Version.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/model/FleetAdvice.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleParser.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::FieldType;
using fleet::RuleOp;
using fleet::RuleParser;
using fleet::RuleSchema;
using PackageOp = fleet::Packages::Op;

namespace
{

const struct
{
    RuleOp op;
    const char* text;
} kOps[] =
{
    { RuleOp::Eq, QT_TRANSLATE_NOOP("RuleForm", "is") },
    { RuleOp::Ne, QT_TRANSLATE_NOOP("RuleForm", "is not") },
    { RuleOp::Ge, QT_TRANSLATE_NOOP("RuleForm", "is at least") },
    { RuleOp::Gt, QT_TRANSLATE_NOOP("RuleForm", "is more than") },
    { RuleOp::Le, QT_TRANSLATE_NOOP("RuleForm", "is at most") },
    { RuleOp::Lt, QT_TRANSLATE_NOOP("RuleForm", "is less than") },
    { RuleOp::VersionGe, QT_TRANSLATE_NOOP("RuleForm", "is version ≥") },
    { RuleOp::VersionGt, QT_TRANSLATE_NOOP("RuleForm", "is version >") },
    { RuleOp::VersionLe, QT_TRANSLATE_NOOP("RuleForm", "is version ≤") },
    { RuleOp::VersionLt, QT_TRANSLATE_NOOP("RuleForm", "is version <") },
    { RuleOp::PackageGe, QT_TRANSLATE_NOOP("RuleForm", "is package version ≥") },
    { RuleOp::PackageGt, QT_TRANSLATE_NOOP("RuleForm", "is package version >") },
    { RuleOp::PackageLe, QT_TRANSLATE_NOOP("RuleForm", "is package version ≤") },
    { RuleOp::PackageLt, QT_TRANSLATE_NOOP("RuleForm", "is package version <") },
    { RuleOp::Contains, QT_TRANSLATE_NOOP("RuleForm", "contains") },
    { RuleOp::StartsWith, QT_TRANSLATE_NOOP("RuleForm", "starts with") },
    { RuleOp::Present, QT_TRANSLATE_NOOP("RuleForm", "is reported") },
    { RuleOp::Absent, QT_TRANSLATE_NOOP("RuleForm", "is not reported") }
};

const struct
{
    PackageOp op;
    const char* text;
} kPackageFixes[] =
{
    { PackageOp::Install, QT_TRANSLATE_NOOP("RuleForm", "Install packages") },
    { PackageOp::Upgrade, QT_TRANSLATE_NOOP("RuleForm", "Update software") },
    { PackageOp::Remove, QT_TRANSLATE_NOOP("RuleForm", "Remove packages") },
    { PackageOp::SystemUpdate, QT_TRANSLATE_NOOP("RuleForm", "Update the operating system") }
};

} // namespace

QString RuleForm::opName(RuleOp op)
{
    return QString::fromStdString(RuleParser::opName(op));
}

int RuleForm::languages()
{
    return int(fleet::ScriptLanguages::all().size());
}

QString RuleForm::valueText(const QJsonValue& v)
{
    if (v.isBool())
    {
        return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    }

    return v.isDouble() ? QString::number(v.toDouble(), 'g', 12) : v.toString();
}

RuleForm::RuleForm(QObject* parent)
    : QObject(parent),
      m_packages(
          [](const QString& typed)
          {
              const auto refs = PushPlanner::packageRefs(typed);

              if (refs.empty() || !fleet::Packages::validName(refs[0].name))
              {
                  return tr("“%1” is not a package name.").arg(typed);
              }

              return !typed.contains(u'=') || fleet::Packages::validVersion(refs[0].version)
                         ? QString()
                         : tr("“%1”: after “=” comes a version.").arg(typed);
          })
{
    const auto onChanged = [this]
    {
        if (!m_loading)
        {
            emit changed();
        }
    };

    connect(&m_packages, &PickModel::changed, this, onChanged);
    fill({});
}

QString RuleForm::said(const std::string& why)
{
    QString text = QString::fromStdString(why);

    if (!text.isEmpty())
    {
        text = text.at(0).toUpper() + text.mid(1) + (text.endsWith(u'.') ? QString() : QStringLiteral("."));
    }

    return text;
}

QString RuleForm::idFrom(const QString& title)
{
    static const QRegularExpression other(QStringLiteral("[^a-z0-9]+"));
    QString id = title.toLower().replace(other, QStringLiteral(" ")).trimmed().replace(u' ', u'-').left(40);

    while (id.endsWith(u'-'))
    {
        id.chop(1);
    }

    return id;
}

void RuleForm::begin(const QJsonObject& rule, const QJsonArray& rules, Save save)
{
    m_loading = true; // nobody looks at half of a rule
    m_save = std::move(save);
    m_rules = rules;
    m_locked = rule.value(u"id").toString();
    m_page = m_written = Fields;
    m_text.clear();
    m_textProblem.clear();
    m_refused.clear();
    m_asText = {};
    m_ownId = m_titled = false;
    fill(rule);
    loadFix(rule.value(u"fix").toObject());
    m_shown = rule.contains(u"notice");
    m_advice = rule.value(u"notice").toString();

    if (rule.contains(u"expr"))
    {
        // several conditions: only the text can say them
        m_page = m_written = Text;

        std::string why;
        QJsonObject bare = rule;

        bare.remove(u"fix");

        const auto parsed = RuleParser::fromJson(QtJson::fromQt(bare), &why);
        const auto text = parsed ? fleet::RuleLanguage::printRule(*parsed) : std::nullopt;

        m_text = text ? QString::fromStdString(*text) : QString();
        judgeText();

        if (!text)
        {
            m_textProblem = tr("This rule uses facts the rule language has no name for.");
        }
    }

    m_loading = false;
    emit fixReplaced(); // first: the script's editor still holds another rule's
    emit changed();
    emit asked();
}

void RuleForm::fill(const QJsonObject& r)
{
    m_id = r.value(u"id").toString();
    m_title = r.value(u"title").toString();
    m_fact = r.value(u"fact").toString();
    m_op = RuleParser::opFromName(r.value(u"op").toString().toStdString()).value_or(RuleOp::Eq);
    m_value = valueText(r.value(u"value"));
    m_group = r.value(u"host_group").toString();

    if (!m_group.isEmpty() && !m_groups.contains(m_group))
    {
        m_groups << m_group;
    }

    offerValues();
}

int RuleForm::packageFix(PackageOp op)
{
    for (int i = 0; i < int(std::size(kPackageFixes)); ++i)
    {
        if (kPackageFixes[i].op == op)
        {
            return languages() + i;
        }
    }

    return 0;
}

void RuleForm::loadFix(const QJsonObject& fix)
{
    m_keptFix = {};
    m_keptWhy.clear();
    m_script.clear();
    m_eol = ScriptText::Eol::Lf;
    m_fix = 0;
    m_packages.choose({});
    offerPackages();

    if (fix.isEmpty())
    {
        return;
    }

    const auto parsed = RuleParser::fixFromJson(QtJson::fromQt(fix), nullptr);

    if (parsed && parsed->packages)
    {
        m_fix = packageFix(parsed->packages->op);
        m_packages.choose(PushPlanner::packageNames(*parsed->packages).split(u' ', Qt::SkipEmptyParts));
        offerPackages();

        if (m_fix >= languages())
        {
            return;
        }
    }

    const auto& all = fleet::ScriptLanguages::all();
    for (int i = 0; i < languages(); ++i)
    {
        if (all[i].id == fix.value(u"interpreter").toString().toStdString())
        {
            m_fix = i;
        }
    }

    const QByteArray script = fix.value(u"script").toString().toUtf8();
    const auto loaded = ScriptText::load(script, ScriptText::Eol::Lf);

    m_eol = loaded.eol;

    if (parsed && !parsed->packages && loaded.error.isEmpty())
    {
        m_script = script;
        return;
    }

    m_keptFix = fix; // a copy without its text, or one this editor can't hold
    m_keptWhy = tr("This fix can't be edited here. %1").arg(loaded.error).trimmed();
}

void RuleForm::setMachines(const QJsonArray& machines)
{
    m_machines = machines;
    m_groups = PushPlanner::groups(machines);

    if (!m_group.isEmpty() && !m_groups.contains(m_group))
    {
        m_groups << m_group;
    }

    offerFacts();
    offerValues();
    offerPackages();
    emit changed();
}

void RuleForm::offerFacts()
{
    m_facts.clear();

    for (const auto& object : RuleSchema::objects())
    {
        if (object.keyed)
        {
            continue;
        }

        for (const auto& known : object.fields)
        {
            m_facts << QString::fromStdString(known.factKey);
        }
    }

    for (const QString& product : PushPlanner::products(m_machines))
    {
        m_facts << QStringLiteral("product.%1.installed").arg(product);
    }

    for (const QString& package :
         PushPlanner::factKeys(m_machines, QStringLiteral("package."), { QStringLiteral(".version") }))
    {
        m_facts << QStringLiteral("package.%1.version").arg(package);
    }

    const QStringList ofVolumes{ QStringLiteral(".free"), QStringLiteral(".used_percent") };
    for (const QString& volume : PushPlanner::factKeys(m_machines, QStringLiteral("volume."), ofVolumes))
    {
        for (const QString& figure : ofVolumes)
        {
            m_facts << QStringLiteral("volume.") + volume + figure;
        }
    }

    m_facts.sort();
}

void RuleForm::offerPackages()
{
    if (const auto op = fixOp())
    {
        m_packages.offer(PushPlanner::packageChoices(m_machines, *op));
    }
}

std::optional<fleet::ResolvedField> RuleForm::field() const
{
    return RuleSchema::resolve(RuleSchema::pathFor(m_fact.toStdString()));
}

// Only the operators the fact takes, and its answers where they are known. An operator that came with the rule stays.
void RuleForm::offerValues()
{
    const auto currentField = field();

    m_ops.clear();

    for (const auto& o : kOps)
    {
        if (!currentField || o.op == RuleOp::Present || o.op == RuleOp::Absent ||
            !RuleSchema::opText(currentField->field->type, o.op).empty() || (existing() && o.op == m_op))
        {
            m_ops << o.op;
        }
    }

    if (!m_ops.contains(m_op))
    {
        m_op = m_ops.first();
    }

    m_values.clear();

    if (currentField && currentField->field->type == FieldType::Bool)
    {
        m_values = QStringList{ QStringLiteral("true"), QStringLiteral("false") };
    }

    if (currentField)
    {
        for (const std::string& c : currentField->field->choices)
        {
            m_values << QString::fromStdString(c);
        }
    }

    const bool fixed = !m_values.isEmpty();

    for (const QJsonValue& m : m_machines)
    {
        const QString seen = valueText(m[u"facts"][m_fact]);
        if (!fixed && !seen.isEmpty() && !m_values.contains(seen) && m_values.size() < kMaxSeen)
        {
            m_values << seen;
        }
    }

    if (fixed && !m_values.contains(m_value))
    {
        m_value = m_values.first();
    }
}

bool RuleForm::fixedValues() const
{
    const auto currentField = field();

    return currentField && (currentField->field->type == FieldType::Bool || !currentField->field->choices.empty());
}

QString RuleForm::unit() const
{
    const auto currentField = field();

    return currentField ? QString::fromStdString(currentField->field->baseUnit) : QString();
}

QString RuleForm::factAbout() const
{
    const auto currentField = field();

    return currentField ? QString::fromStdString(currentField->field->description) : QString();
}

QStringList RuleForm::ops() const
{
    QStringList out;

    for (const RuleOp op : m_ops)
    {
        const auto isSame = [op](const auto& known)
        {
            return known.op == op;
        };

        const auto known = std::ranges::find_if(kOps, isSame);
        if (known != std::end(kOps))
        {
            out << QCoreApplication::translate("RuleForm", known->text);
        }
    }

    return out;
}

QStringList RuleForm::groups() const
{
    return QStringList{ tr("Every machine") } + m_groups;
}

void RuleForm::setTitle(const QString& t)
{
    m_title = t;
    m_titled = true;

    if (!m_ownId && !existing())
    {
        m_id = idFrom(t);
    }

    emit changed();
}

void RuleForm::setId(const QString& id)
{
    if (existing())
    {
        return;
    }

    m_id = id;
    m_ownId = true;
    emit changed();
}

void RuleForm::setFact(const QString& f)
{
    if (f.trimmed() == m_fact)
    {
        return;
    }

    m_fact = f.trimmed();
    offerValues();
    emit changed();
}

void RuleForm::setOp(int op)
{
    if (op < 0 || op >= m_ops.size())
    {
        return;
    }

    m_op = m_ops[op];
    emit changed();
}

void RuleForm::setValue(const QString& v)
{
    m_value = v;
    emit changed();
}

void RuleForm::setGroup(int group)
{
    m_group = group > 0 ? m_groups.value(group - 1) : QString();
    emit changed();
}

QString RuleForm::condition(QJsonObject probe) const
{
    const QJsonObject good
    {
        {
            "id",
            "x"
        },
        {
            "title",
            "x"
        },
        {
            "fact",
            "x"
        },
        {
            "op",
            "present"
        }
    };

    for (auto it = good.begin(); it != good.end(); ++it)
    {
        if (!probe.contains(it.key()))
        {
            probe.insert(it.key(), it.value());
        }
    }

    std::string why;

    return RuleParser::fromJson(QtJson::fromQt(probe), &why) ? QString() : said(why);
}

bool RuleForm::taken(const QString& id) const
{
    const auto matches = [&](const QJsonValue& r)
    {
        return r[u"id"].toString() == id;
    };

    return !existing() && std::ranges::any_of(m_rules, matches);
}

// An empty field is not wrong before it was used: `whyNot` says what is missing.
QString RuleForm::titleProblem() const
{
    return m_title.isEmpty() && !m_titled ? QString() : condition({ { "title", m_title.trimmed() } });
}

QString RuleForm::idProblem() const
{
    if (m_id.isEmpty() && !m_ownId)
    {
        return {};
    }

    return taken(m_id.trimmed()) ? tr("There is already a rule with that id.")
                                 : condition({ { "id", m_id.trimmed() } });
}

QString RuleForm::factProblem() const
{
    return m_fact.isEmpty() ? QString() : condition({ { "fact", m_fact } });
}

QString RuleForm::valueProblem() const
{
    if (!takesValue() || m_value.trimmed().isEmpty())
    {
        return {};
    }

    const auto currentField = field();
    const auto type = currentField ? currentField->field->type : FieldType::Text;
    bool number = false;

    m_value.trimmed().toDouble(&number);

    if ((type == FieldType::Number || type == FieldType::Size || type == FieldType::Duration) && !number)
    {
        return unit().isEmpty() ? tr("A number goes here.") : tr("A number goes here, in %1.").arg(unit());
    }

    if (type == FieldType::Version && !base::Version::parse(m_value.trimmed().toStdString()))
    {
        return tr("A version looks like 1.2.0.");
    }

    return condition({ { "op", opName(m_op) }, { "value", fields().value(u"value") } });
}

QJsonObject RuleForm::fields() const
{
    return RuleForm::compose(m_id, m_title, m_fact, opName(m_op), m_value, m_group);
}

void RuleForm::setPage(int page)
{
    if (page == m_page || page < Fields || page > Fix)
    {
        return;
    }

    m_refused.clear();

    if (page != Fix && page != m_written)
    {
        m_refused = page == Text ? toText() : toFields();
    }

    if (m_refused.isEmpty())
    {
        m_page = page;
    }
    else if (m_page == Fix)
    {
        m_page = m_written; // where it can be put right
    }

    if (m_page != Fix)
    {
        m_written = m_page;
    }

    emit changed();
}

QString RuleForm::toText()
{
    if (m_title.isEmpty() && m_id.isEmpty() && m_fact.isEmpty())
    {
        m_text.clear();
        judgeText();
        return {};
    }

    if (const QString why = fieldsProblem(); !why.isEmpty())
    {
        return tr("The text can't be shown yet. %1").arg(why);
    }

    std::string reason;
    const auto parsed = RuleParser::fromJson(QtJson::fromQt(fields()), &reason);

    if (!parsed)
    {
        return said(reason);
    }

    const auto text = fleet::RuleLanguage::printRule(*parsed);

    if (!text)
    {
        return tr("That fact has no name in the rule language. Use the form for it.");
    }

    m_text = QString::fromStdString(*text);
    judgeText();
    return {};
}

QString RuleForm::toFields()
{
    if (m_text.trimmed().isEmpty())
    {
        return {};
    }

    if (!m_textProblem.isEmpty())
    {
        return tr("Correct the text first.");
    }

    if (m_asText.contains(u"expr"))
    {
        return tr("This rule combines several conditions; the form can only show one.");
    }

    fill(m_asText);
    m_ownId = m_titled = true;
    return {};
}

QString RuleForm::pageProblem() const
{
    if (!m_refused.isEmpty())
    {
        return m_refused;
    }

    return m_page == Text && m_textProblem.isEmpty() && m_asText.contains(u"expr")
               ? tr("The form is off: this rule combines several conditions.")
               : QString();
}

void RuleForm::setText(const QString& t)
{
    if (t == m_text)
    {
        return;
    }

    m_text = t;
    m_refused.clear();
    judgeText();
    emit changed();
}

void RuleForm::judgeText()
{
    m_asText = {};
    m_textProblem.clear();

    if (m_text.trimmed().isEmpty())
    {
        return;
    }

    const auto parsed = fleet::RuleLanguage::parse(m_text.toStdString());

    if (!parsed.ok())
    {
        const auto& error = parsed.errors.front();

        m_textProblem =
            tr("Line %1, column %2: %3").arg(error.line).arg(error.column).arg(QString::fromStdString(error.message));

        if (parsed.errors.size() > 1)
        {
            m_textProblem += tr(" (and %1 more)").arg(parsed.errors.size() - 1);
        }

        return;
    }

    if (parsed.rules.empty())
    {
        return void(m_textProblem = tr("Write one rule: rule <id> \"name\": <condition>"));
    }

    if (parsed.rules.size() != 1)
    {
        return void(m_textProblem = tr("This editor takes one rule; found %1.").arg(parsed.rules.size()));
    }

    const QString id = QString::fromStdString(parsed.rules.front().id);

    if (existing() && id != m_locked)
    {
        return void(m_textProblem = tr("The id of an existing rule can't change (it is '%1').").arg(m_locked));
    }

    if (taken(id))
    {
        return void(m_textProblem = tr("There is already a rule with that id."));
    }

    m_asText = QtJson::toQt(RuleParser::toJson(parsed.rules.front())).toObject();
}

QStringList RuleForm::fixes() const
{
    QStringList out;

    for (const auto& l : fleet::ScriptLanguages::all())
    {
        out << tr("Script: %1").arg(QString::fromStdString(l.name));
    }

    for (const auto& p : kPackageFixes)
    {
        out << QCoreApplication::translate("RuleForm", p.text);
    }

    return out;
}

std::optional<PackageOp> RuleForm::fixOp() const
{
    if (m_fix < languages())
    {
        return std::nullopt;
    }

    return kPackageFixes[m_fix - languages()].op;
}

void RuleForm::setFix(int fix)
{
    if (fix < 0 || fix >= languages() + int(std::size(kPackageFixes)) || fixKept())
    {
        return;
    }

    m_fix = fix;
    offerPackages();
    emit changed();
}

QString RuleForm::fixLanguage() const
{
    return fixOp() ? QString() : QString::fromStdString(fleet::ScriptLanguages::all()[m_fix].id);
}

bool RuleForm::fixTakesNames() const
{
    const auto op = fixOp();

    return op && fleet::Packages::takesNames(*op);
}

QString RuleForm::fixHint() const
{
    const auto op = fixOp();

    return op && fixTakesNames() && !fleet::Packages::needsNames(*op) && m_packages.count() == 0
               ? tr("None chosen: every update that waits.")
               : QString();
}

void RuleForm::showFix(code_edit::ScriptDocument* in) const
{
    if (in && in->document())
    {
        in->setText(ScriptText::load(m_script, m_eol).text);
    }
}

void RuleForm::readFix(code_edit::ScriptDocument* from)
{
    if (!from || !from->document() || fixKept())
    {
        return;
    }

    const QByteArray now = ScriptText::bytes(*from->document(), m_eol);

    if (now == m_script)
    {
        return; // its colours changed, not its text
    }

    m_script = now;
    emit changed();
}

QJsonObject RuleForm::fixObject() const
{
    if (fixKept())
    {
        return m_keptFix;
    }

    if (const auto op = fixOp())
    {
        fleet::Packages packages
        {
            *op,
            {}
        };

        if (fixTakesNames())
        {
            packages.packages = PushPlanner::packageRefs(m_packages.chosen().join(u' '));
        }

        return { { "packages", QtJson::toQt(fleet::Packages::toJson(packages)) } };
    }

    if (m_script.trimmed().isEmpty())
    {
        return {};
    }

    return { { "interpreter", fixLanguage() }, { "script", QString::fromUtf8(m_script) } };
}

QString RuleForm::fixProblem() const
{
    const QJsonObject fix = fixObject();
    std::string why;
    const bool good = fix.isEmpty() || RuleParser::fixFromJson(QtJson::fromQt(fix), &why);

    if (fixKept())
    {
        return good ? m_keptWhy : m_keptWhy + u' ' + said(why);
    }

    return good ? QString() : said(why);
}

void RuleForm::setShown(bool on)
{
    if (std::exchange(m_shown, on) != on)
    {
        emit changed();
    }
}

void RuleForm::setAdvice(const QString& a)
{
    if (std::exchange(m_advice, a) != a)
    {
        emit changed();
    }
}

QString RuleForm::adviceProblem() const
{
    return m_shown && !FleetAdvice::validText(m_advice.trimmed().toStdString())
               ? tr("One line of at most %1 characters.").arg(FleetAdvice::kMaxText)
               : QString();
}

QString RuleForm::whyNot() const
{
    QString why;

    return rule(&why) ? QString() : why;
}

QString RuleForm::fieldsProblem() const
{
    if (m_title.trimmed().isEmpty())
    {
        return tr("Give it a name.");
    }

    if (m_id.trimmed().isEmpty())
    {
        return tr("Give it an id.");
    }

    if (m_fact.isEmpty())
    {
        return tr("Choose the fact to check.");
    }

    if (takesValue() && m_value.trimmed().isEmpty())
    {
        return tr("Say which value.");
    }

    for (const QString& p : { titleProblem(), idProblem(), factProblem(), valueProblem() })
    {
        if (!p.isEmpty())
        {
            return p;
        }
    }

    return {};
}

std::optional<QJsonObject> RuleForm::rule(QString* why) const
{
    const auto no = [why](const QString& reason)
    {
        *why = reason;

        return std::nullopt;
    };

    QJsonObject object;

    if (m_written == Text)
    {
        if (!m_textProblem.isEmpty())
        {
            return no(m_page == Text ? tr("Correct the text first.") : m_textProblem);
        }

        if (m_asText.isEmpty())
        {
            return no(tr("Write the rule."));
        }

        object = m_asText;
    }
    else
    {
        if (const QString text = fieldsProblem(); !text.isEmpty())
        {
            return no(text);
        }

        object = fields();
    }

    if (const QString text = adviceProblem(); !text.isEmpty())
    {
        return no(text);
    }

    if (m_shown)
    {
        object.insert(u"notice", m_advice.trimmed());
    }

    if (const QJsonObject fix = fixObject(); !fix.isEmpty())
    {
        object.insert(u"fix", fix);
    }

    std::string reason;
    if (!RuleParser::fromJson(QtJson::fromQt(object), &reason))
    {
        return no(tr("The fix: %1").arg(said(reason)));
    }

    return object;
}

void RuleForm::save()
{
    QString why;
    const auto currentRule = rule(&why);

    if (!currentRule || !m_save)
    {
        return;
    }

    m_refused = m_save(*currentRule);

    if (!m_refused.isEmpty())
    {
        return emit changed();
    }

    emit finished();
}

QJsonObject RuleForm::compose(const QString& id, const QString& title, const QString& fact, const QString& op,
                              const QString& value, const QString& group)
{
    QJsonObject object
    {
        {
            "id",
            id.trimmed()
        },
        {
            "title",
            title.trimmed()
        },
        {
            "fact",
            fact.trimmed()
        },
        {
            "op",
            op
        }
    };

    if (op != u"present" && op != u"absent")
    {
        const QString trimmed = value.trimmed();
        bool num = false;
        const double d = trimmed.toDouble(&num);
        const bool version = op.startsWith(u"version_") || op.startsWith(u"package_");
        if (!version && (trimmed == u"true" || trimmed == u"false"))
        {
            object["value"] = trimmed == u"true";
        }
        else if (!version && num)
        {
            object["value"] = d;
        }
        else
        {
            object["value"] = trimmed;
        }
    }

    if (!group.isEmpty())
    {
        object["host_group"] = group;
    }

    return object;
}

} // namespace updraft::fleet_ui
