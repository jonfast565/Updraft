#include "RuleFiles.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_ui/ComplianceDesk.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleParser.h"

#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::RuleParser;
using ui_style::Tone;

std::optional<QJsonArray> RuleFiles::read(const QByteArray& file, QString* why)
{
    const auto json = file.trimmed().startsWith('{') ? base::Json::parse(file.toStdString()) : std::nullopt;
    const auto rules = json ? rulesOfJson(*json, why) : rulesOfText(file, why);

    if (!rules)
    {
        return std::nullopt;
    }

    if (rules->isEmpty())
    {
        *why = ComplianceDesk::tr("There are no rules in it.");

        return std::nullopt;
    }

    QSet<QString> ids;
    for (const QJsonValue& rule : *rules)
    {
        const QString id = rule[u"id"].toString();

        if (ids.contains(id))
        {
            *why = ComplianceDesk::tr("It has two rules with the id %1.").arg(id);

            return std::nullopt;
        }

        ids << id;
    }

    return rules;
}

std::optional<QJsonArray> RuleFiles::rulesOfJson(const base::Json& json, QString* why)
{
    if (!json["rules"].isArray())
    {
        *why = ComplianceDesk::tr("There is no list of rules in it.");

        return std::nullopt;
    }

    QJsonArray out;

    for (const base::Json& rule : json["rules"].array())
    {
        std::string reason;
        const auto parsed = RuleParser::fromJson(rule, &reason);

        if (!parsed)
        {
            *why = ComplianceDesk::tr("Rule %1 (%2): %3")
                       .arg(out.size() + 1)
                       .arg(QString::fromStdString(rule["id"].asString()), RuleForm::said(reason));

            return std::nullopt;
        }

        out << QtJson::toQt(RuleParser::toJson(*parsed));
    }

    return out;
}

std::optional<QJsonArray> RuleFiles::rulesOfText(const QByteArray& file, QString* why)
{
    const auto parsed = fleet::RuleLanguage::parse(file.toStdString());

    if (!parsed.ok())
    {
        *why = ComplianceDesk::tr("Line %1, column %2: %3")
                   .arg(parsed.errors.front().line)
                   .arg(parsed.errors.front().column)
                   .arg(QString::fromStdString(parsed.errors.front().message));

        return std::nullopt;
    }

    QJsonArray out;

    for (const auto& rule : parsed.rules)
    {
        out << QtJson::toQt(RuleParser::toJson(rule));
    }

    return out;
}

QJsonArray RuleFiles::merged(const QJsonArray& theirs, const QJsonArray& ours, int* replaced)
{
    QJsonArray out = theirs;

    for (const QJsonValue& value : ours)
    {
        QJsonObject mine = value.toObject();

        const auto matches = [&](const QJsonValue& rule)
        {
            return rule[u"id"] == mine.value(u"id");
        };

        const auto at = std::ranges::find_if(out, matches);

        if (at == out.end())
        {
            out << mine;
            continue;
        }

        keepActions((*at).toObject(), &mine);

        *at = mine;

        ++*replaced;
    }

    return out;
}

void RuleFiles::keepActions(const QJsonObject& old, QJsonObject* mine)
{
    for (const QString& kept : { QStringLiteral("fix"), QStringLiteral("notice") })
    {
        if (old.contains(kept) && !mine->contains(kept))
        {
            mine->insert(kept, old.value(kept));
        }
    }
}

void RuleFiles::take(const QString& path, const SureQuestion::Ask& ask)
{
    QFile file(path);

    if (!file.open(QIODevice::ReadOnly))
    {
        return m_core->showNotice(ComplianceDesk::tr("That file can't be read: %1").arg(file.errorString()),
                                  Tone::Danger);
    }

    if (file.size() > kMaxImport)
    {
        return m_core->showNotice(ComplianceDesk::tr("That file is too large for rules."), Tone::Danger);
    }

    QString why;
    const auto rules = read(file.readAll(), &why);

    if (!rules)
    {
        return m_core->showNotice(ComplianceDesk::tr("Those rules can't be imported. %1").arg(why), Tone::Danger);
    }

    int replaced = 0;

    merged(m_core->rules(), *rules, &replaced);

    const int added = int(rules->size()) - replaced;

    const auto addRules = [this, mine = *rules]
    {
        int n = 0;

        m_core->saveRules(merged(m_core->rules(), mine, &n)); // onto the rules as they are by now
    };

    ask(
    {
        rules->size() == 1 ? ComplianceDesk::tr("Import 1 rule?")
                           : ComplianceDesk::tr("Import %1 rules?").arg(rules->size()),
        ComplianceDesk::tr("Adds %1 and replaces %2. The other rules stay.").arg(added).arg(replaced),
        ComplianceDesk::tr("Import")
    },
        addRules);
}

void RuleFiles::save(const std::function<QString()>& askPath)
{
    const QByteArray json = QJsonDocument(QJsonObject{ { "rules", m_core->rules() } }).toJson(QJsonDocument::Indented);
    if (const QString path = askPath(); !path.isEmpty())
    {
        m_core->saveCsv(path, json.toStdString());
    }
}

void RuleFiles::copy()
{
    QGuiApplication::clipboard()->setText(
        QString::fromUtf8(QJsonDocument(QJsonObject{ { "rules", m_core->rules() } }).toJson(QJsonDocument::Indented)));
    m_core->showNotice(ComplianceDesk::tr("Copied the rules as JSON."), Tone::Success);
}

} // namespace updraft::fleet_ui
