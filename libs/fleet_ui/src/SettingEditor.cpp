#include "updraft/fleet_ui/SettingEditor.h"

#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/DialogParts.h"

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

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }

struct Named { const char *section, *name; };
const std::map<std::string, Named> &names()
{
    static const std::map<std::string, Named> all = {
        {"host_groups", {"Machine", "Groups"}},
        {"report.label", {"Machine", "Name in the console"}},
        {"products", {"Updates", "Products"}},
        {"install_mode", {"Updates", "Install"}},
        {"check_interval_minutes", {"Updates", "Check every (min)"}},
        {"jitter_percent", {"Updates", "Spread checks by (%)"}},
        {"defer_on_metered", {"Updates", "Wait on a metered line"}},
        {"max_bytes_per_sec", {"Updates", "Download limit (bytes/s)"}},
        {"keep_packages", {"Updates", "Old versions kept"}},
        {"undo_window_hours", {"Updates", "Undo possible for (h)"}},
        {"maintenance_window", {"Updates", "Maintenance window"}},
        {"install_schedule", {"Updates", "Schedule"}},
        {"source.kind", {"Where updates come from", "Kind"}},
        {"source.url", {"Where updates come from", "Address"}},
        {"policy_repo", {"Where updates come from", "GitHub repository"}},
        {"policy_ref", {"Where updates come from", "Branch or tag"}},
        {"nearby", {"Where updates come from", "Machines nearby"}},
        {"report.state", {"Reports", "Installed versions"}},
        {"report.telemetry", {"Reports", "Telemetry"}},
        {"report.posture", {"Reports", "Security state"}},
        {"report.identify", {"Reports", "Computer name"}},
        {"report.commands", {"Reports", "Take commands"}},
        {"report.live", {"Reports", "Live connection"}},
        {"report.install_logs", {"Reports", "Install logs"}},
        {"report.wake.network", {"Wake", "Network"}},
        {"wake.send", {"Wake", "Wake others"}},
        {"scripts.enabled", {"Scripts", "Allowed"}},
        {"scripts.interpreters", {"Scripts", "Interpreters"}},
        {"scripts.max_output_kib", {"Scripts", "Output kept (KiB)"}},
        {"scripts.encryption", {"Scripts", "Encryption"}},
        {"terminal.enabled", {"Terminal", "Allowed"}},
        {"terminal.max_minutes", {"Terminal", "Longest session (min)"}},
        {"terminal.shell", {"Terminal", "Shell"}},
        {"desktop.enabled", {"Remote desktop", "Allowed"}},
        {"desktop.control", {"Remote desktop", "Mouse and keyboard"}},
        {"desktop.macros", {"Remote desktop", "Macros"}},
        {"desktop.ask", {"Remote desktop", "Ask the person there"}},
        {"desktop.max_minutes", {"Remote desktop", "Longest session (min)"}},
        {"desktop.max_fps", {"Remote desktop", "Pictures a second"}},
        {"restart.enabled", {"Restart", "Allowed"}},
        {"restart.defer_hours", {"Restart", "Can be put off for (h)"}},
        {"restart.warn_minutes", {"Restart", "Warning before (min)"}},
        {"restart.window", {"Restart", "Hours"}},
        {"os_updates.enabled", {"System updates", "Allowed"}},
        {"os_updates.timeout_minutes", {"System updates", "Longest run (min)"}},
        {"os_updates.hold", {"System updates", "Can be held back"}},
        {"os_updates.max_hold_days", {"System updates", "Held back at most (days)"}},
        {"os_packages.enabled", {"System packages", "Allowed"}},
        {"os_packages.manager", {"System packages", "Package manager"}},
        {"os_packages.allow", {"System packages", "Which ones"}},
        {"os_packages.remove", {"System packages", "Remove"}},
        {"os_packages.upgrade", {"System packages", "Upgrade"}},
        {"os_packages.timeout_minutes", {"System packages", "Longest run (min)"}},
        {"external_installers.enabled", {"Vendor installers", "Allowed"}},
        {"external_installers.products", {"Vendor installers", "Products"}},
        {"external_installers.hosts", {"Vendor installers", "Hosts"}},
        {"external_installers.licenses", {"Vendor installers", "Licences accepted"}},
        {"downloads.enabled", {"Files", "Download to machines"}},
        {"downloads.max_gib", {"Files", "Largest download (GiB)"}},
        {"downloads.hosts", {"Files", "Download from"}},
        {"downloads.dir", {"Files", "Download to"}},
        {"collect.enabled", {"Files", "Collect from machines"}},
        {"collect.max_kib", {"Files", "Collected at most (KiB)"}},
        {"collect.entries", {"Files", "What can be collected"}},
        {"vms.enabled", {"Virtual machines", "Allowed"}},
        {"vms.max_vms", {"Virtual machines", "At most"}},
        {"vms.max_memory_mib", {"Virtual machines", "Memory each (MiB)"}},
        {"vms.max_disk_gib", {"Virtual machines", "Disk each (GiB)"}},
        {"vms.max_cpus", {"Virtual machines", "Processors each"}},
        {"vms.max_snapshots", {"Virtual machines", "Snapshots each"}},
        {"vms.max_snapshot_gib", {"Virtual machines", "Snapshot size (GiB)"}},
        {"vms.pictures", {"Virtual machines", "Pictures of the screen"}},
        {"vms.hypervisors", {"Virtual machines", "Hypervisors"}},
        {"vms.dir", {"Virtual machines", "Folder"}},
        {"vms.templates", {"Virtual machines", "Templates"}},
        {"vms.networks", {"Virtual machines", "Networks"}},
        {"guest_tools.auto", {"Virtual machines", "Guest tools by themselves"}},
    };
    return all;
}
} // namespace

SettingName::Words SettingName::of(const std::string &path)
{
    const auto it = names().find(path);
    return it == names().end() ? Words{} : Words{QString::fromLatin1(it->second.section), QString::fromLatin1(it->second.name)};
}

QString SettingName::value(const Entry &e, const Json &v)
{
    if (v.isNull()) return {};
    if (e.type == Type::Flag) return v.asBool() ? QStringLiteral("On") : QStringLiteral("Off");
    if (e.type == Type::Text || e.type == Type::Choice) return q(v.asString());
    if (e.type == Type::Number) return QLocale().toString(qlonglong(v.asInt()));
    QStringList words;
    const bool names = e.type == Type::Texts || std::string(e.path) == "products";
    for (const Json &one : v.array()) words << q(one.isString() ? one.asString() : one["name"].asString());
    if (names) return words.isEmpty() ? QStringLiteral("None") : words.join(QStringLiteral(", "));
    return q(v.dump());
}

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
        else P::say(m_problem, P::reason(1, why));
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
