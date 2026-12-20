#include "updraft/fleet/Netboot.h"
#include "updraft/fleet/Command.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <set>

namespace updraft::fleet {

using base::Json;

namespace {

struct KindName { BootProfile::Kind k; const char *name; };
const KindName kKinds[] = {{BootProfile::Kind::Ubuntu, "ubuntu"}, {BootProfile::Kind::Debian, "debian"}, {BootProfile::Kind::Rhel, "rhel"}};

bool reject(std::string *why, const std::string &msg) { if (why) *why = msg; return false; }

bool lowerHex(std::string_view s, std::size_t n)
{
    return s.size() == n && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// The reader of one profile; each step checks one part and names it in the reason.
class ProfileReader {
public:
    static bool read(const Json &p, std::size_t index, bool typed, BootProfile *out, std::string *why)
    {
        const std::string at = "profile " + std::to_string(index + 1) + ": ";
        if (!p.isObject()) return reject(why, at + "must be an object");
        const auto kind = Netboot::kindFromName(p["kind"].asString());
        out->mac = p["mac"].asString();
        out->hostname = p["hostname"].asString();
        out->cmdline = p["cmdline"].asString();
        out->config = p["config"].asString();
        if (typed) tidy(out);
        if (!p["mac"].isString() || !Netboot::validMac(out->mac)) return reject(why, at + "mac must be lower-case aa:bb:cc:dd:ee:ff");
        if (!p["hostname"].isString() || !Netboot::validHostname(out->hostname)) return reject(why, at + "hostname must be one lower-case DNS label");
        if (!kind) return reject(why, at + "kind must be ubuntu, debian or rhel");
        out->kind = *kind;
        if (!file(p, "kernel", typed, &out->kernel) || !file(p, "initrd", typed, &out->initrd)) return reject(why, at + "kernel and initrd must name a file and its sha256");
        if (!readIso(p, typed, out)) return reject(why, at + (out->kind == BootProfile::Kind::Ubuntu ? "ubuntu needs the iso and its sha256" : "iso is for ubuntu only"));
        if (p.contains("cmdline") && (!p["cmdline"].isString() || !Netboot::validCmdline(out->cmdline)))
            return reject(why, at + "cmdline must be plain printable text without quotes, $, ;, |, &, # or backslashes");
        const bool text = out->config.find('\0') == std::string::npos && base::Text::sanitizeUtf8(out->config) == out->config;
        if (!p["config"].isString() || out->config.empty() || !text) return reject(why, at + "config must be the installer's answer file, as UTF-8 text");
        return true;
    }

private:
    static void tidy(BootProfile *out)
    {
        std::replace(out->mac.begin(), out->mac.end(), '-', ':');
        out->mac = base::Text::lower(out->mac);
        out->hostname = base::Text::lower(out->hostname);
    }

    static bool file(const Json &p, const char *key, bool typed, FileRef *out)
    {
        const Json &f = p[key];
        if (!f.isObject() || !f["name"].isString() || !f["sha256"].isString()) return false;
        *out = {f["name"].asString(), f["sha256"].asString()};
        if (typed) out->sha256 = base::Text::lower(out->sha256);
        return Fetch::validName(out->name) && lowerHex(out->sha256, 64);
    }

    static bool readIso(const Json &p, bool typed, BootProfile *out)
    {
        const bool ubuntu = out->kind == BootProfile::Kind::Ubuntu;
        if (!p.contains("iso")) return !ubuntu;
        return ubuntu && file(p, "iso", typed, &out->iso);
    }
};

Json fileJson(const FileRef &f)
{
    Json o;
    return o.set("name", f.name).set("sha256", f.sha256);
}

} // namespace

std::string Netboot::kindName(BootProfile::Kind k)
{
    for (const auto &e : kKinds)
        if (e.k == k) return e.name;
    return {};
}

std::optional<BootProfile::Kind> Netboot::kindFromName(std::string_view name)
{
    for (const auto &e : kKinds)
        if (name == e.name) return e.k;
    return std::nullopt;
}

bool Netboot::validMac(std::string_view mac)
{
    if (mac.size() != 17) return false;
    for (std::size_t i = 0; i < mac.size(); ++i) {
        const bool colon = i % 3 == 2;
        if (colon != (mac[i] == ':')) return false;
        if (!colon && !lowerHex(mac.substr(i, 1), 1)) return false;
    }
    return true;
}

bool Netboot::validHostname(std::string_view name)
{
    const auto ok = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; };
    return !name.empty() && name.size() <= 63 && name.front() != '-' && name.back() != '-' && std::all_of(name.begin(), name.end(), ok);
}

bool Netboot::validCmdline(std::string_view cmdline)
{
    constexpr std::string_view banned = "\"'`\\$;|&#";
    const auto ok = [&](char c) { return c >= 0x20 && c <= 0x7e && banned.find(c) == std::string_view::npos; };
    return cmdline.size() <= kMaxCmdline && std::all_of(cmdline.begin(), cmdline.end(), ok);
}

Json Netboot::toJson(const Netboot &n)
{
    Json list = Json::Array{};
    for (const BootProfile &p : n.profiles) {
        Json o;
        o.set("mac", p.mac).set("hostname", p.hostname).set("kind", kindName(p.kind));
        o.set("kernel", fileJson(p.kernel)).set("initrd", fileJson(p.initrd)).set("config", p.config);
        if (!p.iso.empty()) o.set("iso", fileJson(p.iso));
        if (!p.cmdline.empty()) o.set("cmdline", p.cmdline);
        list.push(std::move(o));
    }
    return list;
}

bool Netboot::read(const Json &profiles, Netboot *out, std::string *why, bool typed)
{
    if (!profiles.isArray() || profiles.size() > kMaxProfiles) return reject(why, "netboot must list at most 64 profiles");
    Netboot n;
    std::set<std::string> macs, names;
    std::size_t configBytes = 0;
    for (const Json &p : profiles.array()) {
        BootProfile b;
        if (!ProfileReader::read(p, n.profiles.size(), typed, &b, why)) return false;
        if (!macs.insert(b.mac).second) return reject(why, "netboot lists " + b.mac + " twice");
        if (!names.insert(b.hostname).second) return reject(why, "netboot names " + b.hostname + " twice");
        configBytes += b.config.size();
        n.profiles.push_back(std::move(b));
    }
    if (configBytes > kMaxConfigBytes) return reject(why, "netboot configs must total at most 32 KiB");
    *out = std::move(n);
    return true;
}

} // namespace updraft::fleet

namespace updraft::fleet {

namespace {

const char *kDebianConfig = R"(# Debian preseed: https://www.debian.org/releases/stable/example-preseed.txt
d-i debian-installer/locale string en_US.UTF-8
d-i keyboard-configuration/xkb-keymap select us
d-i netcfg/choose_interface select auto
d-i netcfg/get_hostname string {{hostname}}
d-i netcfg/get_domain string lab
d-i mirror/country string manual
d-i mirror/http/hostname string deb.debian.org
d-i mirror/http/directory string /debian
d-i mirror/http/proxy string
d-i passwd/root-login boolean false
d-i passwd/user-fullname string Lab
d-i passwd/username string lab
# replace with: mkpasswd -m sha-512
d-i passwd/user-password-crypted password !
d-i clock-setup/utc boolean true
d-i time/zone string UTC
d-i partman-auto/method string regular
d-i partman-auto/choose_recipe select atomic
d-i partman-partitioning/confirm_write_new_label boolean true
d-i partman/choose_partition select finish
d-i partman/confirm boolean true
d-i partman/confirm_nooverwrite boolean true
tasksel tasksel/first multiselect standard, ssh-server
d-i grub-installer/only_debian boolean true
d-i grub-installer/bootdev string default
# last: tell the boot server this machine is done, so its next boot is from disk
d-i preseed/late_command string wget -q -O /dev/null {{done_url}}
d-i finish-install/reboot_in_progress note
)";

const char *kUbuntuConfig = R"(#cloud-config
# Ubuntu autoinstall: https://canonical-subiquity.readthedocs-hosted.com/en/latest/reference/autoinstall-reference.html
autoinstall:
  version: 1
  identity:
    hostname: {{hostname}}
    username: lab
    # replace with: mkpasswd -m sha-512
    password: "!"
  ssh:
    install-server: true
    allow-pw: false
    authorized-keys: []
  storage:
    layout:
      name: lvm
  late-commands:
    # last: tell the boot server this machine is done, so its next boot is from disk
    - curl -fsS {{done_url}} || wget -q -O /dev/null {{done_url}}
)";

const char *kRhelConfig = R"(# Kickstart (Rocky, Alma, Fedora, RHEL): https://pykickstart.readthedocs.io/
text
url --url=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/
lang en_US.UTF-8
keyboard us
timezone UTC --utc
network --bootproto=dhcp --hostname={{hostname}}
rootpw --lock
user --name=lab --groups=wheel --lock
# sshkey --username=lab "ssh-ed25519 AAAA... you@example"
zerombr
clearpart --all --initlabel
autopart
bootloader
reboot
%packages
@^minimal-environment
%end
# last: tell the boot server this machine is done, so its next boot is from disk
%post --nochroot
curl -fsS {{done_url}}
%end
)";

struct ExampleKind { const char *kind, *configName, *config, *kernel, *initrd, *iso, *cmdline; };
const ExampleKind kExamples[] = {
    {"debian", "lab01.preseed", kDebianConfig, "debian-12-linux", "debian-12-initrd.gz", nullptr, ""},
    {"ubuntu", "lab01.user-data", kUbuntuConfig, "ubuntu-24.04-vmlinuz", "ubuntu-24.04-initrd", "ubuntu-24.04.1-live-server-amd64.iso", ""},
    {"rhel", "lab01.ks", kRhelConfig, "rocky-9-vmlinuz", "rocky-9-initrd.img", nullptr,
     "inst.repo=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/"},
};

std::string folderOf(const std::string &path)
{
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

} // namespace

bool ProfilesFile::read(const std::string &path, Netboot *out, std::string *why)
{
    const auto text = base::Fs::readFile(path, 256 * 1024, why);
    if (!text) return false;
    return parse(*text, folderOf(path), out, why);
}

bool ProfilesFile::parse(std::string_view json, const std::string &folder, Netboot *out, std::string *why)
{
    auto doc = Json::parse(json);
    if (!doc) return reject(why, "the profiles file is not JSON");
    Json list = doc->isObject() ? (*doc)["profiles"] : *doc;
    if (!list.isArray()) return reject(why, "the profiles file must hold a list of profiles");
    Json resolved = Json::Array{};
    for (Json p : list.array()) {
        const std::string config = p["config"].asString();
        if (config.starts_with("@")) {
            const std::string name = config.substr(1);
            if (!Fetch::validName(name)) return reject(why, "\"config\": \"@name\" must name a file next to the profiles file");
            const auto body = base::Fs::readFile(folder + "/" + name, Netboot::kMaxConfigBytes + 1, why);
            if (!body) return reject(why, "cannot read " + name);
            p.set("config", *body);
        }
        resolved.push(std::move(p));
    }
    return Netboot::read(resolved, out, why, true);
}

ProfilesFile::Example ProfilesFile::example(std::string_view kind)
{
    const auto *e = std::find_if(std::begin(kExamples), std::end(kExamples), [&](const ExampleKind &k) { return kind == k.kind; });
    if (e == std::end(kExamples)) return {};
    const std::string fill(64, '0');
    const auto file = [&](const char *name) { return Json().set("name", name).set("sha256", fill); };
    Json p;
    p.set("mac", "52:54:00:12:34:56").set("hostname", "lab01").set("kind", e->kind).set("kernel", file(e->kernel)).set("initrd", file(e->initrd));
    if (e->iso) p.set("iso", file(e->iso));
    if (*e->cmdline) p.set("cmdline", e->cmdline);
    p.set("config", std::string("@") + e->configName);
    Json doc;
    doc.set("profiles", Json::Array{std::move(p)});
    return {doc.dump(2) + "\n", e->configName, e->config};
}

} // namespace updraft::fleet
