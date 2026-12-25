#include "updraft/fleet_ui/SettingShape.h"

#include "updraft/manage/Items.h"
#include "updraft/base/Idn.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/Packages.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet/Wake.h"
#include "updraft/github/Release.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/model/InstallSchedule.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QRegularExpression>

#include <algorithm>
#include <map>

namespace updraft::fleet_ui {

using base::Json;
using Part = SettingPart;

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }
QString tr(const char *text) { return QCoreApplication::translate("SettingShape", text); }
const std::vector<std::string> kDays{"mon", "tue", "wed", "thu", "fri", "sat", "sun"};

bool fits(const QString &text, const char *pattern) { return QRegularExpression(QRegularExpression::anchoredPattern(QLatin1String(pattern))).match(text).hasMatch(); }

// The rules behind the texts of more than one setting.
class Rules {
public:
    static QString time(const QString &t) { return MaintenanceWindow::fromJson(Json().set("start", t.toStdString()).set("end", "00:00"), nullptr) ? QString() : tr("A time like 22:00."); }
    static QString moment(const QString &t) { return InstallSchedule::parseTime(t.toStdString()) ? QString() : tr("A date and time like 2026-12-20T02:00."); }
    static QString path(const QString &p) { return SettingCheck::absolute(p) ? QString() : tr("The whole path, such as /var/log or C:\\Logs."); }
    // The parser reads paths as the system it runs on does, so a Windows path is shown to it in the other spelling.
    static QString pattern(const QString &p)
    {
        const bool windows = fits(p, R"([A-Za-z]:[\\/].*|\\\\[^\\].*)");
        const QString plain = windows ? u'/' + QString(p).replace(u'\\', u'/').remove(QRegularExpression(QStringLiteral("^([A-Za-z]:/|//)"))) : p;
        return SettingCheck::absolute(p) && bundle::OwnFile::validPattern(plain.toStdString()) ? QString() : tr("The whole path, with * and ? in the file name alone.");
    }
    static QString address(const QString &t)
    {
        const QHostAddress a(t);
        const bool four = a.protocol() == QAbstractSocket::IPv4Protocol && a.toString() == t;
        const bool six = a.protocol() == QAbstractSocket::IPv6Protocol && !t.contains(u'%');
        bool mapped = false;
        const quint32 inside = a.toIPv4Address(&mapped);
        const bool any = a == QHostAddress(QHostAddress::AnyIPv4) || a == QHostAddress(QHostAddress::AnyIPv6) || (six && mapped && inside == 0);
        return (four || six) && !any ? QString() : tr("One IP address of that machine.");
    }
    static QString peer(const QString &t)
    {
        const auto u = base::Url::parse(t.toStdString());
        const bool plain = u && (u->scheme() == "http" || u->scheme() == "https") && !u->host().empty() && u->userInfo().empty() && (u->path().empty() || u->path() == "/") && !u->hasQuery() && !u->hasFragment() && u->port() != 0;
        return plain ? QString() : tr("An address like http://10.0.0.5:8071.");
    }
    static QString repo(const QString &t) { return RepoRef::parse(t.toStdString()).isValid() ? QString() : tr("As owner/name."); }
    static QString source(const QString &t)
    {
        const auto u = base::Url::parse(t.toStdString());
        if (u && !u->userInfo().empty()) return tr("Without a user name or password.");
        const bool here = u && u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost");
        return u && (u->scheme() == "https" || u->scheme() == "file" || here) && !u->hasQuery() && !u->hasFragment() ? QString() : tr("An https address, without ? or #.");
    }
    static QString host(const QString &t)
    {
        const auto ascii = base::Idn::toAscii(t.toStdString());
        return ascii && fits(q(*ascii), "[A-Za-z0-9.-]{1,253}") ? QString() : tr("A host name, without https, port or path.");
    }
    static QString matches(const QString &t, const char *pattern, const char *words) { return fits(t, pattern) ? QString() : tr(words); }
};

std::string firstOf(const std::string &why) { return why.empty() ? why : std::string(1, char(std::toupper(static_cast<unsigned char>(why[0])))) + why.substr(1); }

template <class T> QString parsed(const Json &v)
{
    std::string why;
    return T::fromJson(v, &why) ? QString() : q(firstOf(why)) + u'.';
}

QString daysOf(const Json &days)
{
    QStringList out;
    for (const Json &d : days.array()) out << q(d.asString()).left(3).toLower();
    return out.join(u' ');
}

QString dayWords(const Json &days)
{
    static const std::map<QString, const char *> names{{"mon", QT_TRANSLATE_NOOP("SettingShape", "Mon")}, {"tue", QT_TRANSLATE_NOOP("SettingShape", "Tue")}, {"wed", QT_TRANSLATE_NOOP("SettingShape", "Wed")}, {"thu", QT_TRANSLATE_NOOP("SettingShape", "Thu")},
                                                       {"fri", QT_TRANSLATE_NOOP("SettingShape", "Fri")}, {"sat", QT_TRANSLATE_NOOP("SettingShape", "Sat")}, {"sun", QT_TRANSLATE_NOOP("SettingShape", "Sun")}};
    QStringList out;
    for (const QString &d : daysOf(days).split(u' ', Qt::SkipEmptyParts)) if (const auto it = names.find(d); it != names.end()) out << tr(it->second);
    return out.isEmpty() ? tr("Every day") : out.join(QStringLiteral(", "));
}

QString windowWords(const Json &w) { return w.size() == 0 ? tr("At any time") : tr("%1, %2 to %3").arg(dayWords(w["days"]), q(w["start"].asString()), q(w["end"].asString())); }

QString scheduleWords(const Json &s)
{
    QStringList out;
    if (s.contains("install_at")) out << tr("not before %1").arg(q(s["install_at"].asString()).replace(u'T', u' '));
    if (s.contains("at")) out << tr("%1 at %2, for %3 min").arg(dayWords(s["days"]), q(s["at"].asString())).arg(s["duration_minutes"].asInt(120));
    QString all = out.join(QStringLiteral("; "));
    return all.left(1).toUpper() + all.mid(1);
}

Part text(const char *key, const char *label, std::function<QString(const QString &)> check = {}, const char *hint = "", bool needed = false)
{
    Part p;
    p.key = QLatin1String(key);
    p.label = tr(label);
    p.hint = *hint ? tr(hint) : QString();
    p.check = std::move(check);
    p.needed = needed;
    return p;
}
Part number(const char *key, const char *label, std::int64_t least, std::int64_t most, const char *hint = "")
{
    Part p = text(key, label, {}, hint);
    p.kind = Part::Number;
    p.least = least;
    p.most = most;
    return p;
}
Part choice(const char *key, const char *label, const QStringList &words, std::vector<Json> values, const char *hint = "")
{
    Part p = text(key, label, {}, hint);
    p.kind = Part::Choice;
    p.choices = words;
    p.values = std::move(values);
    return p;
}
Part lines(const char *key, const char *label, std::function<QString(const QString &)> check, const char *hint, bool needed = false)
{
    Part p = text(key, label, std::move(check), hint, needed);
    p.kind = Part::Lines;
    return p;
}
Part days(const std::string &key)
{
    Part p = text(key.c_str(), "Days", {}, "None ticked: every day.");
    p.kind = Part::Days;
    return p;
}

// "at", "days", ... of a schedule that is the setting itself, or a part of a product.
std::vector<Part> scheduleParts(const std::string &under)
{
    const std::string at = under + "at", from = under + "install_at", minutes = under + "duration_minutes";
    return {text(at.c_str(), "Starts at", &Rules::time, "Such as 02:30, the machine's own time."), days(under + "days"), number(minutes.c_str(), "For (min)", 1, 1439, "120 when empty."),
            text(from.c_str(), "Not before", &Rules::moment, "Such as 2026-12-20T02:00.")};
}

SettingShape window()
{
    SettingShape s;
    Part when = choice("", "Installs", {tr("At certain hours"), tr("At any time")}, {});
    when.which = [](const Json &o) { return o.size() == 0 ? 1 : 0; };
    when.pick = [](Json *o, int i) { *o = i == 1 ? Json(Json::Object{}) : o->size() > 0 ? *o : Json().set("start", "").set("end", ""); };
    const auto hours = [](const Json &o) { return o.size() > 0; };
    Part from = text("start", "From", &Rules::time, "Such as 22:00, the machine's own time.", true), to = text("end", "Until", &Rules::time, "Earlier than the start: the next morning.", true), on = days("days");
    for (Part *p : {&from, &to, &on}) p->has = hours;
    s.parts = {when, from, to, on};
    s.fresh = Json().set("start", "").set("end", "");
    s.problem = &parsed<MaintenanceWindow>;
    s.words = &windowWords;
    return s;
}

SettingShape schedule()
{
    SettingShape s;
    s.parts = scheduleParts({});
    s.problem = &parsed<InstallSchedule>;
    s.words = &scheduleWords;
    return s;
}

QString nearbyProblem(const Json &o)
{
    if (o.size() == 0) return tr("Fill in one of them.");
    if (o.contains("serve") && !o["serve"]["enabled"].isBool()) return tr("Say whether it hands them out.");
    if (o["serve"]["enabled"].asBool() && o["serve"]["bind"].asString().empty()) return tr("Fill in: Its address");
    return o["from"].size() > 8 ? tr("At most 8 addresses.") : QString();
}

SettingShape nearby()
{
    SettingShape s;
    s.parts = {choice("serve.enabled", "Hands updates to others", {tr("Not set"), tr("Yes"), tr("No")}, {Json(), Json(true), Json(false)}), text("serve.bind", "Its address", &Rules::address, "One IP address of that machine, so this is best set for one machine."),
               number("serve.port", "Port", 1, 65535), lines("from", "Gets updates from", &Rules::peer, "One address a line, such as http://10.0.0.5:8071. At most 8.")};
    s.problem = &nearbyProblem;
    s.words = [](const Json &o) {
        QStringList out;
        if (o["serve"]["enabled"].asBool()) out << tr("hands out at %1").arg(q(o["serve"]["bind"].asString()));
        if (o["from"].size() > 0) out << tr("from %1").arg(q(o["from"][0].asString())) + (o["from"].size() > 1 ? tr(" and %1 more").arg(o["from"].size() - 1) : QString());
        const QString all = out.join(QStringLiteral("; "));
        return all.isEmpty() ? tr("Off") : all.left(1).toUpper() + all.mid(1);
    };
    return s;
}

bool isPackage(const Json &p) { return p.contains("package"); }

Part productKind()
{
    Part p = choice("", "Comes from", {tr("Releases"), tr("The system's packages")}, {}, "Releases: the place under “Where updates come from”.");
    p.which = [](const Json &o) { return isPackage(o) ? 1 : 0; };
    p.pick = [](Json *o, int i) {
        for (const char *key : {"repo", "tag_prefix", "install_mode", "install_dir", "self", "self_confirm_ms", "self_swap_timeout_ms", "package"}) o->erase(key);
        if (i == 1) o->set("package", Json().set("name", ""));
    };
    return p;
}

QString productProblem(const Json &p)
{
    const std::string &name = p["name"].asString();
    if (name.empty()) return tr("Fill in: Name");
    if (isPackage(p) && p["package"]["name"].asString().empty()) return tr("Fill in: Package");
    if ((isPackage(p) || !p.contains("repo")) && !StaticLayout::validSegment(name)) return tr("A name without / \\ ? # and %.");
    return p.contains("install_schedule") ? parsed<InstallSchedule>(p["install_schedule"]) : QString();
}

QString productsProblem(const Json &all)
{
    std::vector<std::string> names, packages;
    const auto twice = [](std::vector<std::string> *seen, const std::string &one) { const bool had = std::find(seen->begin(), seen->end(), one) != seen->end(); seen->push_back(one); return had; };
    for (const Json &p : all.array()) {
        const QString called = q(p["name"].asString());
        if (const QString why = productProblem(p); !why.isEmpty()) return called.isEmpty() ? why : QStringLiteral("%1: %2").arg(called, why);
        if (twice(&names, p["name"].asString()) || (isPackage(p) && twice(&packages, p["package"]["name"].asString()))) return tr("%1 is there twice.").arg(called);
    }
    return {};
}

SettingShape products()
{
    SettingShape s;
    s.layout = SettingShape::List;
    s.entry = tr("Product");
    Part repo = text("repo", "GitHub repository", &Rules::repo, "As owner/name. Only for updates from GitHub."), tag = text("tag_prefix", "Tags start with"), dir = text("install_dir", "Folder", &Rules::path, "Empty: the usual place.");
    Part package = text("package.name", "Package", [](const QString &t) { return fleet::Packages::validName(t.toStdString()) ? QString() : tr("A package's name."); }, "", true);
    Part mode = choice("install_mode", "Install", {tr("As on the machine"), tr("By itself"), tr("Ask first"), tr("Only download")}, {Json(), "auto", "ask", "download-only"});
    Part self = choice("self", "It is the agent itself", {tr("No"), tr("Yes")}, {Json(), true}), confirm = number("self_confirm_ms", "Confirmed after (ms)", 1, 86400000), swap = number("self_swap_timeout_ms", "Given up after (ms)", 1, 86400000);
    package.has = &isPackage;
    for (Part *p : {&repo, &tag, &dir, &mode, &self}) p->has = [](const Json &o) { return !isPackage(o); };
    for (Part *p : {&confirm, &swap}) p->has = [](const Json &o) { return o["self"].asBool(); };
    s.parts = {text("name", "Name", {}, "", true), productKind(), repo, package, text("channel", "Channel", {}, "“stable” when empty."), tag, mode, dir,
               lines("health_check", "Check afterwards", {}, "A program and its arguments, one a line."), number("health_check_timeout_ms", "The check may take (ms)", 1, 86400000)};
    for (Part &p : scheduleParts("install_schedule.")) s.parts.push_back(std::move(p));
    for (Part *p : {&self, &confirm, &swap}) s.parts.push_back(*p);
    s.problem = &productsProblem;
    s.words = [](const Json &p) { return isPackage(p) ? tr("Package %1").arg(q(p["package"]["name"].asString())) : p.contains("repo") ? q(p["repo"].asString()) : tr("Releases"); };
    return s;
}

SettingShape entries()
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = tr("Collection");
    s.most = 64;
    s.fresh = Json(Json::Array{});
    s.nameProblem = [](const QString &n) { return fleet::Collect::validName(n.toStdString()) ? QString() : tr("At most 40 lower-case letters, digits, - and _."); };
    s.parts = {lines("", "Files", &Rules::pattern, "One path a line; * and ? in the file name. At most 32.", true)};
    s.problem = [](const Json &all) {
        for (const auto &[name, paths] : all.object()) if (paths.size() < 1 || paths.size() > 32) return QStringLiteral("%1: %2").arg(q(name), tr("1 to 32 paths."));
        return QString();
    };
    s.words = [](const Json &paths) { return q(paths[0].asString()) + (paths.size() > 1 ? tr(" and %1 more").arg(paths.size() - 1) : QString()); };
    return s;
}

QString vmName(const QString &n) { return fleet::Vms::validName(n.toStdString()) ? QString() : tr("At most 40 lower-case letters, digits and -, starting with a letter."); }

SettingShape templates()
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = tr("Template");
    s.fresh = Json("");
    s.nameProblem = &vmName;
    s.parts = {text("", "Where it is", {}, "The path of a .vmx or .vhdx, a VM's name, or its Proxmox number.", true)};
    s.problem = [](const Json &) { return QString(); };
    s.words = [](const Json &t) { return q(t.asString()); };
    return s;
}

// By the rules the agent reads them with (AgentConfig).
SettingShape images()
{
    static const char *const kVolume = R"([A-Za-z0-9_][A-Za-z0-9_.-]*:import/[A-Za-z0-9_][A-Za-z0-9_.-]*\.(qcow2|raw|vmdk))";
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = tr("Disk image");
    s.nameProblem = &vmName;
    s.parts = {text("file", "File", &Rules::path, "On the machine with the hypervisor: .qcow2, .raw, .vmdk or .vhdx."),
               choice("format", "Format", {tr("As its name says"), "qcow2", "raw", "vmdk", "vhdx"}, {Json(), "qcow2", "raw", "vmdk", "vhdx"}, "For a name like .img."),
               text("seed", "First start (cloud-init)", &Rules::path, "A user-data file, such as one that lets you sign in. Empty: none."),
               text("proxmox", "On Proxmox", [](const QString &t) { return Rules::matches(t, kVolume, QT_TRANSLATE_NOOP("SettingShape", "<storage>:import/<file>, a .qcow2, .raw or .vmdk.")); }, "<storage>:import/<file>")};
    s.problem = [](const Json &all) {
        for (const auto &[name, image] : all.object()) {
            const std::string file = image["file"].asString();
            const QString at = q(name) + QStringLiteral(": ");
            if (file.empty() && image["proxmox"].asString().empty()) return at + tr("Fill in: File");
            static const QRegularExpression says(QStringLiteral("\\.(qcow2|raw|vmdk|vhdx)$"), QRegularExpression::CaseInsensitiveOption);
            if (!file.empty() && image["format"].asString().empty() && !says.match(q(file)).hasMatch()) return at + tr("Its name does not say the format.");
        }
        return QString();
    };
    s.words = [](const Json &i) { return q(i["file"].asString().empty() ? i["proxmox"].asString() : i["file"].asString()); };
    return s;
}

// A network's name on each hypervisor, by the rules of the agent's hosts.
std::vector<Part> networkParts()
{
    struct Def { const char *key, *label, *pattern, *hint; };
    static const std::vector<Def> all{
        {"fusion", "VMware Fusion", "nat|hostonly|bridged|vmnet[0-9]{1,3}", QT_TRANSLATE_NOOP("SettingShape", "nat, hostonly, bridged or vmnet and a number.")},
        {"utm", "UTM", "shared|host|bridged:[A-Za-z0-9]{1,15}", QT_TRANSLATE_NOOP("SettingShape", "shared, host or bridged:<interface>.")},
        {"libvirt", "libvirt", "user|bridge:[A-Za-z0-9_][A-Za-z0-9_.-]{0,14}", QT_TRANSLATE_NOOP("SettingShape", "user or bridge:<interface>.")},
        {"hyperv", "Hyper-V", R"([^*?\[\]`\x00-\x1f\x7f]{1,64})", QT_TRANSLATE_NOOP("SettingShape", "The name of a virtual switch.")},
        {"tart", "Tart", "shared|host|bridged:(?!list$)[A-Za-z0-9]{1,15}", QT_TRANSLATE_NOOP("SettingShape", "shared, host or bridged:<interface>.")},
        {"virtualbox", "VirtualBox", R"(nat|(natnetwork|hostonly|hostonlynet|bridged):[^\x00-\x1f\x7f]{1,128})", QT_TRANSLATE_NOOP("SettingShape", "nat, or natnetwork:, hostonly:, hostonlynet: or bridged: and a name.")},
        {"proxmox", "Proxmox", "[A-Za-z0-9_][A-Za-z0-9_.-]{0,14}(:([1-9][0-9]{0,2}|[1-3][0-9]{3}|40[0-8][0-9]|409[0-4]))?", QT_TRANSLATE_NOOP("SettingShape", "A bridge, or <bridge>:<vlan tag>.")},
        {"qemu", "QEMU", "user", QT_TRANSLATE_NOOP("SettingShape", "user, the only one there is.")}};
    std::vector<Part> parts;
    for (const Def &d : all) parts.push_back(text(d.key, d.label, [d](const QString &t) { return t.toUtf8().size() > 140 ? tr(d.hint) : Rules::matches(t, d.pattern, d.hint); }, d.hint));
    return parts;
}

SettingShape networks()
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = tr("Network");
    s.nameProblem = &vmName;
    s.parts = networkParts();
    s.problem = [](const Json &all) {
        for (const auto &[name, net] : all.object()) if (net.size() == 0) return QStringLiteral("%1: %2").arg(q(name), tr("Say what it is on one hypervisor."));
        return QString();
    };
    s.words = [parts = s.parts](const Json &net) {
        QStringList out;
        for (const Part &p : parts) if (const QString t = p.read(net); !t.isEmpty()) out << QStringLiteral("%1 %2").arg(p.label, t);
        return out.join(QStringLiteral(", "));
    };
    return s;
}

SettingShape admins()
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = tr("Account");
    s.most = 32;
    s.fresh = Json(60);
    s.nameProblem = [](const QString &n) { return QString::fromStdString(fleet::AccountChange::nameProblem(n.toStdString())); };
    s.parts = {number("", "At most, each time (minutes)", fleet::AccountChange::kLeastMinutes, fleet::AccountChange::kMostMinutes, "Accounts on a machine has them to choose from.")};
    s.problem = [](const Json &all) {
        for (const auto &[name, most] : all.object()) if (!most.integer()) return QStringLiteral("%1: %2").arg(q(name), tr("Say for how long at most."));
        return QString();
    };
    s.words = [](const Json &most) { return q(fleet::AccountChange::howLong(int(most.asInt()))); };
    return s;
}

const std::map<std::string, SettingShape> &shapes()
{
    static const std::map<std::string, SettingShape> all{{"maintenance_window", window()}, {"restart.window", window()}, {"install_schedule", schedule()}, {"nearby", nearby()},
                                                         {"products", products()}, {"collect.entries", entries()}, {"vms.templates", templates()}, {"vms.networks", networks()}, {"vms.images", images()}, {"self_service.admin", admins()}};
    return all;
}

} // namespace

// ---- one field

QString SettingPart::read(const Json &entry) const
{
    const Json v = key.isEmpty() ? entry : SettingsSchema::at(entry, key.toStdString());
    if (kind == Number) return v.integer() ? QString::number(*v.integer()) : QString();
    if (kind == Days) return daysOf(v);
    if (kind == Lines) {
        QStringList all;
        for (const Json &one : v.array()) all << q(one.asString());
        return all.join(u'\n');
    }
    if (kind == Text) return q(v.asString());
    const auto it = std::find(values.begin(), values.end(), v);
    return QString::number(which ? which(entry) : it == values.end() ? 0 : int(it - values.begin()));
}

QString SettingPart::problem(const QString &typed) const
{
    if (kind == Number && !typed.trimmed().isEmpty()) {
        bool ok = false;
        const qint64 n = typed.trimmed().toLongLong(&ok);
        return ok && n >= least && n <= most ? QString() : tr("A number from %1 to %2.").arg(least).arg(most);
    }
    if (!check || (kind != Text && kind != Lines)) return {};
    for (const QString &line : typed.split(u'\n')) if (const QString one = line.trimmed(); !one.isEmpty()) if (const QString why = check(one); !why.isEmpty()) return why;
    return {};
}

void SettingPart::write(Json *entry, const QString &typed) const
{
    if (pick) return pick(entry, typed.toInt());
    Json v;
    const QString one = typed.trimmed();
    if (kind == Choice) v = values.at(std::size_t(std::clamp(one.toInt(), 0, int(values.size()) - 1)));
    else if (one.isEmpty() || !problem(typed).isEmpty()) v = Json();
    else if (kind == Text) v = Json(one.toStdString());
    else if (kind == Number) v = Json(std::int64_t(one.toLongLong()));
    else {
        v = Json(Json::Array{});
        for (const QString &line : one.split(kind == Days ? u' ' : u'\n')) if (const QString l = line.trimmed(); !l.isEmpty()) v.push(l.toStdString());
    }
    if (!key.isEmpty()) return SettingsSchema::set(entry, key.toStdString(), std::move(v));
    *entry = !v.isNull() ? std::move(v) : kind == Lines ? Json(Json::Array{}) : Json("");
}

// ---- a setting

const SettingShape *SettingShape::of(const std::string &path)
{
    const auto it = shapes().find(path);
    return it == shapes().end() ? nullptr : &it->second;
}

QStringList SettingShape::paths()
{
    QStringList all;
    for (const auto &[path, shape] : shapes()) all << q(path);
    return all;
}

QString SettingShape::summary(const Json &value) const
{
    if (layout == One) return words(value);
    QStringList names;
    if (layout == List) for (const Json &one : value.array()) names << q(one["name"].asString());
    else for (const auto &[name, one] : value.object()) names << q(name);
    return names.isEmpty() ? tr("None") : names.join(QStringLiteral(", "));
}

// ---- texts

bool SettingCheck::absolute(const QString &path) { return path.startsWith(u'/') || fits(path, R"([A-Za-z]:[\\/].*|\\\\[^\\].*)"); }

QString SettingCheck::text(const std::string &path, const QString &one)
{
    using Rule = std::function<QString(const QString &)>;
    static const std::map<std::string, Rule> rules{
        {"source.url", &Rules::source}, {"policy_repo", &Rules::repo}, {"downloads.hosts", &Rules::host}, {"downloads.dir", &Rules::path}, {"terminal.shell", &Rules::path}, {"vms.dir", &Rules::path},
        {"report.wake.network", [](const QString &t) { return fleet::Wake::validNetwork(t.toStdString()) ? QString() : tr("1 to 40 letters, digits, . _ or -."); }},
        {"self_service.services", [](const QString &t) { return manage::Limits::serviceName(t.toStdString()) ? QString() : tr("One line of at most 200 characters."); }},
        {"vms.hypervisors", [](const QString &t) { return fleet::Vms::knownHypervisor(t.toStdString()) ? QString() : tr("One of %1.").arg(q(fleet::Vms::hypervisorList())); }},
        {"scripts.interpreters", [](const QString &t) { return fleet::ScriptLanguages::find(t.toStdString()) ? QString() : tr("No script language is called that."); }}};
    const auto it = rules.find(path);
    return it == rules.end() ? QString() : it->second(one);
}

QString SettingCheck::value(const std::string &path, const Json &v)
{
    if (const SettingShape *shape = SettingShape::of(path)) return shape->problem(v);
    for (const Json &one : v.array()) if (const QString why = text(path, q(one.asString())); !why.isEmpty()) return why;
    return v.isString() ? text(path, q(v.asString())) : QString();
}

QStringList SettingCheck::known(const SettingsSchema::Entry &e)
{
    const std::string path = e.path;
    QStringList out;
    for (const std::string &one : path == "vms.hypervisors" ? fleet::Vms::hypervisors() : path == "scripts.interpreters" ? fleet::ScriptLanguages::ids() : e.choices) out << q(one);
    return out;
}

QString SettingCheck::hint(const std::string &path)
{
    static const std::map<std::string, const char *> hints{{"max_bytes_per_sec", QT_TRANSLATE_NOOP("SettingShape", "0: no limit.")}, {"source.url", QT_TRANSLATE_NOOP("SettingShape", "The https address of an update server.")}, {"policy_repo", QT_TRANSLATE_NOOP("SettingShape", "As owner/name.")},
        {"self_service.services", QT_TRANSLATE_NOOP("SettingShape", "As the machine calls them. Services and logs on a machine has them to choose from.")},
        {"downloads.hosts", QT_TRANSLATE_NOOP("SettingShape", "Host names, without https.")}, {"terminal.shell", QT_TRANSLATE_NOOP("SettingShape", "The whole path of a program there.")}};
    const auto it = hints.find(path);
    return it == hints.end() ? QString() : tr(it->second);
}

} // namespace updraft::fleet_ui
