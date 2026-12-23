#include "updraft/packager/Recipe.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/Platforms.h"

#include <algorithm>

namespace updraft::packager {

using base::Text;
using Kind = Finding::Kind;
using Way = Recipe::Way;
using Type = InstallerSpec::Type;

namespace {

bool hasControl(const std::string &s)
{
    return std::ranges::any_of(s, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
}

// An absolute path on the machine it is for, which need not be a path here.
bool isFolderOn(const std::string &os, const std::string &path)
{
    const std::string s = Text::replaceAll(path, "\\", "/");
    const auto parts = Text::split(s, '/');
    if (hasControl(s) || Text::contains(s, "\"") || std::ranges::find(parts, "..") != parts.end()) return false;
    const bool drive = s.size() > 3 && Text::lower(s.substr(0, 1)) >= "a" && Text::lower(s.substr(0, 1)) <= "z" && s.substr(1, 2) == ":/";
    return os == "windows" ? drive : s.size() > 1 && s.front() == '/' && s[1] != '/';
}

} // namespace

std::vector<Way> Recipe::ways(const Finding &found, const std::string &platform)
{
    const bool old = Platforms::old(platform);
    switch (found.kind) {
    case Kind::Installer:
        if (old || found.type != Type::Custom) return {Way::Installer};
        return {Way::Installer, Way::Package};
    case Kind::DiskImage:
    case Kind::OldArchive: return {Way::Installer};
    case Kind::MacApp: return {Way::Image};
    case Kind::UpdraftPackage: return {Way::AsIs};
    case Kind::Program:
        if (old) return {Way::Installer};
        return Platforms::os(platform) == "windows" ? std::vector<Way>{Way::Package, Way::Installer} : std::vector<Way>{Way::Package};
    case Kind::Script: return {old ? Way::Installer : Way::Package};
    case Kind::LinuxPackage:
    case Kind::Folder:
    case Kind::File: return {Way::Package};
    }
    return {Way::Package};
}

Recipe Recipe::suggest(const Finding &found)
{
    Recipe r;
    r.platform = found.platforms.empty() ? std::string() : found.platforms.front();
    r.way = ways(found, r.platform).front();
    r.name = found.name;
    r.product = found.in(Kind::UpdraftPackage) ? found.name : FileName::productId(found.name);
    r.version = found.version;
    // A setup program nobody knows the silent switch of would wait for a click that never comes.
    r.attended = found.in(Kind::Installer) && found.type == Type::Custom && found.quiet.empty();
    r.arguments = found.quiet;
    if (found.in(Kind::Script) || found.in(Kind::LinuxPackage)) r.start = FileName::plain(base::Fs::utf8(base::Fs::path(found.path).filename()));
    if (found.in(Kind::Folder) && !found.starters.empty()) {
        const std::string lower = Text::lower(found.starters.front());
        if (Text::contains(lower, "setup") || Text::contains(lower, "install")) r.start = found.starters.front();
    }
    return r;
}

std::optional<Recipe::Problem> Recipe::problem(const Finding &found) const
{
    const auto known = [&](Way w) { const auto all = ways(found, platform); return std::ranges::find(all, w) != all.end(); };
    if (std::ranges::find(found.platforms, platform) == found.platforms.end() || !known(way)) return Problem{Field::Platform, "Choose a system it can run on"};
    if (way != Way::AsIs && (name.empty() || FileName::plain(name) != name)) return Problem{Field::Name, name.empty() ? "Give it a name" : "The name can't hold signs like \" $ / :"};
    if (way != Way::AsIs && !FileName::isProductId(product)) return Problem{Field::Product, "Use letters, numbers and dashes"};
    if (version.empty()) return Problem{Field::Version, "Give it a version"};
    if (!base::Version::parse(version)) return Problem{Field::Version, "Use three numbers, like 1.2.0"};
    if (arguments.size() > InstallerSpec::kMaxArgs) return Problem{Field::Arguments, "Too many arguments"};
    for (const std::string &a : arguments)
        if (a.empty() || a.size() > InstallerSpec::kMaxArgLength || hasControl(a) || Text::contains(a, "\"")) return Problem{Field::Arguments, "Leave out quotation marks inside an argument"};
    if (way != Way::Package) {
        std::string why;
        if (way != Way::AsIs && !InstallerSpec::fromJson(installer(found).toJson(), &why)) return Problem{Field::Arguments, why};
        return std::nullopt;
    }
    if (!folder.empty() && !isFolderOn(Platforms::os(platform), folder)) return Problem{Field::Folder, "Give a whole path, like " + usualFolder(found)};
    if (!start.empty() && FileName::plain(start) != start) return Problem{Field::Start, "Its name holds signs a command can't"};
    return std::nullopt;
}

std::string Recipe::usualFolder(const Finding &found) const
{
    const std::string os = Platforms::os(platform);
    const bool leftBehind = found.in(Kind::Script) || found.in(Kind::LinuxPackage);   // run once; it is not something people open
    if (os == "windows") return (leftBehind ? "C:\\ProgramData\\" : "C:\\Program Files\\") + name;
    if (os == "macos" || os == "macosx") return (leftBehind ? "/Library/Application Support/" : "/Applications/") + name;
    return (leftBehind ? "/var/lib/" : "/opt/") + name;
}

InstallerSpec Recipe::installer(const Finding &found) const
{
    InstallerSpec s;
    const bool old = Platforms::old(platform);
    const bool image = way == Way::Image || found.in(Kind::DiskImage);
    s.type = image ? (old ? Type::Custom : Type::Dmg) : found.type.value_or(Type::Custom);
    if (!image) { s.args = arguments; s.attended = attended; }
    // MSI's own way to say that Windows has to restart; the setup programs made around one pass it on.
    if (Platforms::os(platform) == "windows" && s.type != Type::Dmg) s.rebootCodes = {3010};
    if (found.signer && !old) s.signer = InstallerSpec::Signer{{}, found.signer->team};
    return s;
}

std::string Recipe::offeredIn(const Finding &found, const std::string &platform)
{
    if (!found.in(Kind::Program) && !found.in(Kind::Installer)) return {};
    const bool menu = found.program && found.program->windowed && Platforms::os(platform) != "macos";
    if (Platforms::old(platform)) return {};
    return menu ? (Platforms::os(platform) == "windows" ? "Start menu" : "Applications menu") : "PATH";
}

} // namespace updraft::packager
