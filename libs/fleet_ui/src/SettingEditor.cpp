#include "updraft/fleet_ui/SettingEditor.h"

#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QComboBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QVBoxLayout>

#include <map>

namespace updraft::fleet_ui {

using base::Json;
using Entry = SettingsSchema::Entry;
using Type = SettingsSchema::Type;
using P = DialogParts;

namespace { QString q(const std::string &s) { return QString::fromStdString(s); } }

SettingDialog::SettingDialog(const Entry &entry, const Json &now, const QString &where, QWidget *parent)
    : QDialog(parent), m_entry(entry), m_ok(P::button(QStringLiteral("Save"), true)), m_problem(P::callout())
{
    const auto words = SettingName::of(entry.path);
    m_name = words.section + QStringLiteral(": ") + words.name;
    setWindowTitle(m_name);
    static const std::map<Type, void (SettingDialog::*)(const Json &)> build{{Type::Flag, &SettingDialog::buildFlag}, {Type::Number, &SettingDialog::buildNumber}, {Type::Choice, &SettingDialog::buildChoice},
                                                                            {Type::Text, &SettingDialog::buildText}, {Type::Texts, &SettingDialog::buildTexts}, {Type::Object, &SettingDialog::buildObject}};
    (this->*build.at(entry.type))(now);
    m_field->setAccessibleName(m_name);
    auto *cancel = P::button(QStringLiteral("Cancel"));
    auto *l = new QVBoxLayout(this);
    l->addWidget(P::text(QStringLiteral("For: %1").arg(where), true));
    l->addWidget(m_field);
    if (entry.part == SettingsSchema::Part::Protected) l->addWidget(P::text(QStringLiteral("A person has to sign this one."), true));
    l->addWidget(m_problem);
    l->addLayout(P::right({cancel, m_ok}));
    setMinimumWidth(400);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, [this] {
        QString why;
        if (value(&why)) accept();
        else P::say(m_problem, ServerReason::text(1, why));
    });
}

std::optional<Json> SettingDialog::value(QString *why) const
{
    auto v = m_read(why);
    if (!v) return std::nullopt;
    *why = q(SettingsSchema::valueProblem(m_entry, *v));
    return why->isEmpty() ? v : std::nullopt;
}

void SettingDialog::buildFlag(const Json &now)
{
    auto *box = new QComboBox;
    box->addItems({QStringLiteral("On"), QStringLiteral("Off")});
    box->setCurrentIndex(now.isNull() || now.asBool() ? 0 : 1);
    m_field = box;
    m_read = [box](QString *) { return Json(box->currentIndex() == 0); };
}

void SettingDialog::buildNumber(const Json &now)
{
    if (m_entry.most > INT_MAX) {   // a spin box ends there
        auto *e = P::field(m_name);
        e->setText(now.isNull() ? QString() : QString::number(now.asInt()));
        m_field = e;
        m_read = [e](QString *why) -> std::optional<Json> {
            bool ok = false;
            const qlonglong n = e->text().trimmed().toLongLong(&ok);
            if (ok) return Json(std::int64_t(n));
            *why = QStringLiteral("that is not a number");
            return std::nullopt;
        };
        return;
    }
    auto *box = new QSpinBox;
    box->setRange(int(m_entry.least), int(m_entry.most));
    if (!now.isNull()) box->setValue(int(now.asInt()));
    m_field = box;
    m_read = [box](QString *) { return Json(std::int64_t(box->value())); };
}

void SettingDialog::buildChoice(const Json &now)
{
    auto *box = new QComboBox;
    for (const std::string &c : m_entry.choices) box->addItem(q(c));
    box->setCurrentIndex(std::max(0, box->findText(q(now.asString()))));
    m_field = box;
    m_read = [box](QString *) { return Json(box->currentText().toStdString()); };
}

void SettingDialog::buildText(const Json &now)
{
    auto *e = P::field(m_name);
    e->setPlaceholderText({});
    e->setText(q(now.asString()));
    m_field = e;
    m_read = [e](QString *) { return Json(e->text().trimmed().toStdString()); };
}

void SettingDialog::buildTexts(const Json &now)
{
    auto *list = new PickList(m_name);
    QStringList known, chosen;
    for (const std::string &c : m_entry.choices) known << q(c);
    for (const Json &one : now.array()) chosen << q(one.asString());
    list->offer(known + chosen);
    list->setText(chosen.join(u' '));
    m_field = list;
    m_read = [list](QString *) {
        Json out = Json::Array{};
        for (const QString &one : list->chosen()) out.push(one.toStdString());
        return out;
    };
}

// As in agent.json: these have parts of their own.
void SettingDialog::buildObject(const Json &now)
{
    auto *e = new QPlainTextEdit(now.isNull() ? QString() : q(now.dump(2)));
    e->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    e->setPlaceholderText(QStringLiteral("As \"%1\" in agent.json").arg(QString::fromLatin1(m_entry.path)));
    e->setMinimumHeight(180);
    m_field = e;
    m_read = [e](QString *why) -> std::optional<Json> {
        std::string problem;
        auto v = Json::parse(e->toPlainText().toStdString(), &problem);
        if (!v) *why = q(problem.empty() ? "that is not JSON" : problem);
        return v;
    };
}

} // namespace updraft::fleet_ui
