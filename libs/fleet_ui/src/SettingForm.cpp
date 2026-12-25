#include "updraft/fleet_ui/SettingForm.h"

#include "updraft/fleet_ui/SettingName.h"
#include "updraft/ui_style/Theme.h"

#include <algorithm>

namespace updraft::fleet_ui {

using base::Json;
using Type = SettingsSchema::Type;
using ui_style::Tone;

namespace { QString q(const std::string &s) { return QString::fromStdString(s); } }

SettingForm::SettingForm(QObject *parent)
    : QObject(parent), m_names([this](const QString &one) { return m_entry ? SettingCheck::text(m_entry->path, one) : QString(); }), m_entries({"text", "line", "tone"}), m_parts({"label", "kind", "text", "problem", "hint", "options", "option"})
{
    connect(&m_names, &PickModel::changed, this, &SettingForm::changed);
}

void SettingForm::begin(const SettingsSchema::Entry &entry, const Json &now, const QString &where, const QStringList &offers, Save save)
{
    m_entry = &entry;
    m_shape = entry.type == Type::Object ? SettingShape::of(entry.path) : nullptr;
    m_where = where;
    m_save = std::move(save);
    m_busy = false;
    m_refused.clear();
    m_known.clear();
    m_text = entry.type == Type::Number && now.integer() ? QString::number(*now.integer()) : q(now.asString());
    m_option = -1;
    if (entry.type == Type::Flag && now.isBool()) m_option = now.asBool() ? 0 : 1;
    if (entry.type == Type::Choice && now.isString()) m_option = int(options().indexOf(q(now.asString())));
    QStringList chosen, known = SettingCheck::known(entry) + offers;
    for (const Json &one : now.array()) if (one.isString()) chosen << q(one.asString());
    known.removeDuplicates();
    m_names.offer(entry.type == Type::Texts ? known : QStringList());
    m_names.choose(entry.type == Type::Texts ? chosen : QStringList());
    take(now);
    emit changed();
    emit asked();
}

void SettingForm::know(const QMap<QString, QStringList> &answers)
{
    m_known = answers;
    if (m_shape && m_save) showParts();
}

void SettingForm::take(const Json &now)
{
    m_items.clear();
    if (m_shape && m_shape->layout == SettingShape::One) m_items << Item{m_next++, {}, now.isNull() ? m_shape->fresh : now, {}};
    if (m_shape && m_shape->layout == SettingShape::List) for (const Json &one : now.array()) m_items << Item{m_next++, {}, one, {}};
    if (m_shape && m_shape->layout == SettingShape::Named) for (const auto &[name, one] : now.object()) m_items << Item{m_next++, q(name), one, {}};
    m_at = m_items.isEmpty() ? 0 : m_items.first().id;
    showParts();
}

void SettingForm::answer(const QString &why)
{
    if (!m_busy) return;
    m_busy = false;
    m_refused = why;
    if (why.isEmpty()) return close();
    emit changed();
}

void SettingForm::close()
{
    m_save = {};
    m_busy = false;
    emit finished();
}

QString SettingForm::title() const
{
    if (!m_entry) return {};
    const auto words = SettingName::of(m_entry->path);
    return words.section + QStringLiteral(": ") + words.name;
}

int SettingForm::kind() const
{
    static const QHash<int, int> kinds{{int(Type::Flag), Options}, {int(Type::Choice), Options}, {int(Type::Number), Text}, {int(Type::Text), Text}, {int(Type::Texts), Names}, {int(Type::Object), Parts}};
    return m_entry ? kinds.value(int(m_entry->type)) : int(Options);
}

QString SettingForm::hint() const
{
    if (!m_entry) return {};
    const QString more = SettingCheck::hint(m_entry->path);
    return m_entry->type == Type::Number && more.isEmpty() ? tr("%1 to %2.").arg(m_entry->least).arg(m_entry->most) : more;
}

QStringList SettingForm::options() const
{
    if (!m_entry) return {};
    if (m_entry->type == Type::Flag) return {tr("On"), tr("Off")};
    QStringList out;
    if (m_entry->type == Type::Choice) for (const std::string &c : m_entry->choices) out << q(c);
    return out;
}

void SettingForm::touched()
{
    m_refused.clear();
    emit changed();
}

void SettingForm::setText(const QString &text)
{
    if (text == m_text) return;
    m_text = text;
    touched();
}

void SettingForm::setOption(int option)
{
    if (option == m_option || option < 0 || option >= options().size()) return;
    m_option = option;
    touched();
}

QString SettingForm::problem() const
{
    if (!m_entry || kind() != Text || m_text.trimmed().isEmpty()) return {};
    const QString one = m_text.trimmed();
    if (m_entry->type == Type::Number) {
        bool ok = false;
        const qint64 n = one.toLongLong(&ok);
        return ok && n >= m_entry->least && n <= m_entry->most ? QString() : tr("A number from %1 to %2.").arg(m_entry->least).arg(m_entry->most);
    }
    if (!SettingsSchema::valueProblem(*m_entry, Json(one.toStdString())).empty()) return tr("One line of at most %1 characters.").arg(m_entry->most);
    return SettingCheck::text(m_entry->path, one);
}

// ---- entries and their fields

SettingForm::Item *SettingForm::current()
{
    const auto it = std::find_if(m_items.begin(), m_items.end(), [this](const Item &i) { return i.id == m_at; });
    return it == m_items.end() ? nullptr : &*it;
}

QString SettingForm::itemTitle(const Item &i) const
{
    const QString name = m_shape->layout == SettingShape::Named ? i.name : q(i.value["name"].asString());
    return name.isEmpty() ? tr("New") : name;
}

QString SettingForm::nameProblem(const Item &i) const
{
    if (!m_shape || m_shape->layout != SettingShape::Named || i.name.isEmpty()) return {};
    if (const QString why = m_shape->nameProblem(i.name); !why.isEmpty()) return why;
    return std::count_if(m_items.begin(), m_items.end(), [&](const Item &o) { return o.name == i.name; }) > 1 ? tr("That name is there already.") : QString();
}

QString SettingForm::itemProblem(const Item &i, bool missing) const
{
    if (const QString why = nameProblem(i); !why.isEmpty()) return QStringLiteral("%1: %2").arg(tr("Name"), why);
    if (missing && m_shape->layout == SettingShape::Named && i.name.isEmpty()) return tr("Fill in: %1").arg(tr("Name"));
    for (const SettingPart &p : m_shape->parts) {
        if (!has(i, p)) continue;
        const QString now = typed(i, p);
        if (const QString why = p.problem(now); !why.isEmpty()) return QStringLiteral("%1: %2").arg(p.label, why);
        if (missing && p.needed && now.trimmed().isEmpty()) return tr("Fill in: %1").arg(p.label);
    }
    return {};
}

void SettingForm::showParts()
{
    QList<QVariantMap> rows, fields;
    for (const Item &i : m_items) {
        const QString wrong = itemProblem(i, false), open = itemProblem(i, true);
        rows << QVariantMap{{"key", QString::number(i.id)}, {"text", itemTitle(i)}, {"line", !open.isEmpty() ? open : m_shape->words(i.value)}, {"tone", int(!wrong.isEmpty() ? Tone::Danger : open.isEmpty() ? Tone::Neutral : Tone::Warning)}};
    }
    const Item *now = current();
    if (now && m_shape->layout == SettingShape::Named)
        fields << QVariantMap{{"key", kName}, {"label", tr("Name")}, {"kind", int(PartText)}, {"text", now->name}, {"problem", nameProblem(*now)}, {"hint", QString()}, {"options", QStringList()}, {"option", 0}};
    if (now) for (const SettingPart &p : m_shape->parts) {
        if (!has(*now, p)) continue;
        const QString text = typed(*now, p);
        // The value itself has no name in the file; its row needs one that is not empty.
        fields << QVariantMap{{"key", p.key.isEmpty() ? QStringLiteral("=value") : p.key}, {"label", p.label}, {"kind", int(p.kind)}, {"text", text}, {"problem", p.problem(text)}, {"hint", p.hint}, {"options", p.kind == SettingPart::Text ? m_known.value(p.key) : p.choices}, {"option", p.kind == SettingPart::Choice ? text.toInt() : 0}};
    }
    m_entries.put(rows);
    m_parts.put(fields);
}

void SettingForm::setPart(const QString &key, const QString &text)
{
    Item *i = current();
    if (!i) return;
    if (key == QLatin1String(kName)) i->name = text.trimmed();
    else {
        const QString of = key == u"=value" ? QString() : key;
        const auto p = std::find_if(m_shape->parts.begin(), m_shape->parts.end(), [&](const SettingPart &one) { return one.key == of && has(*i, one); });
        if (p == m_shape->parts.end() || typed(*i, *p) == text) return;
        if (p->pick) i->typed.clear();                                            // other fields from here on
        else i->typed[of] = text;
        p->write(&i->value, text);
    }
    showParts();
    touched();
}

void SettingForm::setDay(const QString &key, const QString &day, bool on)
{
    static const QStringList week{"mon", "tue", "wed", "thu", "fri", "sat", "sun"};
    const Item *i = current();
    const int row = m_parts.rowOf(key);
    if (!i || row < 0) return;
    const QStringList now = m_parts.rows()[row].value("text").toString().split(u' ', Qt::SkipEmptyParts);
    QStringList next;
    for (const QString &d : week) if (d == day ? on : now.contains(d)) next << d;
    setPart(key, next.join(u' '));
}

void SettingForm::choose(const QString &entry)
{
    m_at = entry.toInt();
    showParts();
    emit changed();
}

QString SettingForm::whyNotAdd() const { return listed() && m_shape->most > 0 && m_items.size() >= m_shape->most ? tr("At most %1.").arg(m_shape->most) : QString(); }

void SettingForm::add()
{
    if (!listed() || !whyNotAdd().isEmpty()) return;
    m_items << Item{m_next, {}, m_shape->fresh, {}};
    m_at = m_next++;
    showParts();
    touched();
}

void SettingForm::remove()
{
    const Item *now = current();
    if (!listed() || !now) return;
    const int row = int(now - m_items.constData());
    m_items.removeAt(row);
    m_at = m_items.isEmpty() ? 0 : m_items[std::min(row, int(m_items.size()) - 1)].id;
    showParts();
    touched();
}

QString SettingForm::kept() const
{
    const Item *now = current();
    if (!now || !now->value.isObject()) return {};
    QStringList more;
    for (const auto &[key, value] : now->value.object()) {
        const QString name = q(key);
        if (std::none_of(m_shape->parts.begin(), m_shape->parts.end(), [&](const SettingPart &p) { return p.key == name || p.key.startsWith(name + u'.'); })) more << name;
    }
    return more.isEmpty() ? QString() : tr("Also set, and kept as it is: %1").arg(more.join(QStringLiteral(", ")));
}

// ---- the value

Json SettingForm::built() const
{
    if (!m_entry) return {};
    const std::string one = m_text.trimmed().toStdString();
    switch (m_entry->type) {
    case Type::Flag: return m_option < 0 ? Json() : Json(m_option == 0);
    case Type::Choice: return m_option < 0 ? Json() : Json(options()[m_option].toStdString());
    case Type::Number: return one.empty() || !problem().isEmpty() ? Json() : Json(std::int64_t(m_text.trimmed().toLongLong()));
    case Type::Text: return one.empty() ? Json() : Json(one);
    case Type::Texts: {
        Json all = Json::Array{};
        for (const QString &n : m_names.chosen()) all.push(n.toStdString());
        return all;
    }
    case Type::Object: break;
    }
    if (!m_shape || (!listed() && m_items.isEmpty())) return {};
    if (m_shape->layout == SettingShape::One) return m_items.first().value;
    if (m_shape->layout == SettingShape::List) {
        Json all = Json::Array{};
        for (const Item &i : m_items) all.push(i.value);
        return all;
    }
    Json::Object all;
    for (const Item &i : m_items) all[i.name.toStdString()] = i.value;
    return Json(std::move(all));
}

QString SettingForm::whyNot() const
{
    if (!m_entry) return {};
    if (m_busy) return tr("Saving");
    if (kind() == Options && m_option < 0) return tr("Choose one.");
    if (kind() == Text && m_text.trimmed().isEmpty()) return tr("Fill it in.");
    if (const QString why = problem(); !why.isEmpty()) return why;
    if (m_shape) for (const Item &i : m_items) if (const QString why = itemProblem(i, true); !why.isEmpty()) return listed() ? QStringLiteral("%1. %2").arg(itemTitle(i), why) : why;
    const Json v = built();
    if (const std::string why = SettingsSchema::valueProblem(*m_entry, v); !why.empty()) return tr("The server would not take this.");
    return SettingCheck::value(m_entry->path, v);
}

Json SettingForm::value() const { return whyNot().isEmpty() ? built() : Json(); }

void SettingForm::save()
{
    const Json v = value();
    if (v.isNull() || !m_save) return;
    m_busy = true;
    emit changed();
    m_save(v);
}

} // namespace updraft::fleet_ui
