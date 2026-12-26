#include "updraft/fleet_ui/SettingName.h"

#include <QLocale>
#include <QStringList>

#include <map>

namespace updraft::fleet_ui {

using base::Json;
using Entry = SettingsSchema::Entry;
using Type = SettingsSchema::Type;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }

struct Named { const char *section, *name; };
const std::map<std::string, Named> &names()
{
    static const std::map<std::string, Named> all = {
        {"host_groups", {"Machine", "Groups"}},
        {"categories", {"Machine", "Categories"}},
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
        {"report.disks", {"Reports", "Disks and their health"}},
        {"report.accounts", {"Reports", "Local accounts"}},
        {"report.identify", {"Reports", "Computer name"}},
        {"report.details", {"Reports", "Serial number, addresses, user"}},
        {"report.commands", {"Reports", "Take commands"}},
        {"report.live", {"Reports", "Live connection"}},
        {"report.install_logs", {"Reports", "Install logs"}},
        {"report.wake.network", {"Wake", "Network"}},
        {"wake.send", {"Wake", "Wake others"}},
        {"scripts.enabled", {"Scripts", "Allowed"}},
        {"scripts.interpreters", {"Scripts", "Interpreters"}},
        {"scripts.max_output_kib", {"Scripts", "Output kept (KiB)"}},
        {"terminal.enabled", {"Terminal", "Allowed"}},
        {"terminal.max_minutes", {"Terminal", "Longest session (min)"}},
        {"terminal.shell", {"Terminal", "Shell"}},
        {"log.level", {"Agent's own record", "Write down, from"}},
        {"manage.enabled", {"Services and logs", "Allowed"}},
        {"manage.control", {"Services and logs", "Start, stop and end"}},
        {"manage.max_minutes", {"Services and logs", "Longest session (min)"}},
        {"desktop.enabled", {"Remote desktop", "Allowed"}},
        {"desktop.control", {"Remote desktop", "Mouse and keyboard"}},
        {"desktop.macros", {"Remote desktop", "Macros"}},
        {"desktop.ask", {"Remote desktop", "Ask the person there"}},
        {"desktop.hold_input", {"Remote desktop", "Lock their mouse and keyboard"}},
        {"desktop.unattended", {"Remote desktop", "Without anybody there"}},
        {"desktop.max_minutes", {"Remote desktop", "Longest session (min)"}},
        {"desktop.max_fps", {"Remote desktop", "Pictures a second"}},
        {"restart.enabled", {"Restart", "Allowed"}},
        {"restart.defer_hours", {"Restart", "Can be put off for (h)"}},
        {"restart.warn_minutes", {"Restart", "Warning before (min)"}},
        {"restart.window", {"Restart", "Hours"}},
        {"self_update.enabled", {"Updraft", "Updates itself"}},
        {"messages.enabled", {"Messages", "Allowed"}},
        {"accounts.enabled", {"Accounts", "Lock and make administrators"}},
        {"automation.enabled", {"Automation", "Commands no person signed"}},
        {"os_updates.enabled", {"System updates", "Allowed"}},
        {"os_updates.timeout_minutes", {"System updates", "Longest run (min)"}},
        {"os_updates.hold", {"System updates", "Can be held back"}},
        {"os_updates.max_hold_days", {"System updates", "Held back at most (days)"}},
        {"os_packages.enabled", {"System packages", "Allowed"}},
        {"os_packages.manager", {"System packages", "Package manager"}},
        {"os_packages.remove", {"System packages", "Remove"}},
        {"os_packages.upgrade", {"System packages", "Upgrade"}},
        {"os_packages.timeout_minutes", {"System packages", "Longest run (min)"}},
        {"external_installers.enabled", {"Vendor installers", "Allowed"}},
        {"external_installers.without_grant", {"Vendor installers", "Own products without a grant"}},
        {"self_service.admin", {"Self-service", "Become administrator for a time"}},
        {"self_service.health", {"Self-service", "See the computer's health"}},
        {"self_service.help", {"Self-service", "Ask for help"}},
        {"self_service.programs", {"Self-service", "See and end their own programs"}},
        {"self_service.services", {"Self-service", "Services they may restart"}},
        {"portal.enabled", {"Software", "People can choose some"}},
        {"report.software", {"Reports", "Chosen software"}},
        {"report.requests", {"Reports", "Requests for software"}},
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
        {"vms.images", {"Virtual machines", "Disk images"}},
        {"vms.copy_any", {"Virtual machines", "Copy any VM of the host"}},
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

} // namespace updraft::fleet_ui
