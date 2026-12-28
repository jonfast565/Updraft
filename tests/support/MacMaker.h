// +--------------------------------------------------------------------------------------------------+
// | File:        MacMaker.h                                                                          |
// | Description: Small Mac applications, and disk images of them, made with the system's own tools   |
// |              and signed without a certificate.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

#include "TestUtil.h"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace updraft::test
{

// Small Mac applications, and disk images of them, made with the system's own tools and signed without a certificate.
class MacMaker
{
public:
    explicit MacMaker(std::string root)
        : m_root(std::move(root))
    {}

    static bool tool(const std::string& program, const std::vector<std::string>& args)
    {
        return base::Process::run(program, args).ok();
    }

    // <folder>/<name>.app: a real program, and a version to tell one from another.
    static std::string app(const std::string& folder, const std::string& name, const std::string& id,
                           const std::string& version, bool sign = true)
    {
        const std::string path = folder + "/" + name + ".app";
        const std::string program = path + "/Contents/MacOS/" + name;

        base::Fs::makeDirs(path + "/Contents/MacOS");
        base::Fs::makeDirs(path + "/Contents/Resources");

        std::error_code ec;

        std::filesystem::copy_file("/bin/sleep", program, std::filesystem::copy_options::overwrite_existing, ec);
        writeFile(path + "/Contents/Resources/version", version);
        writeFile(path + "/Contents/Info.plist",
                  "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict><key>CFBundleIdentifier</key><string>" + id +
                      "</string><key>CFBundleExecutable</key><string>" + name +
                      "</string><key>CFBundlePackageType</key><string>APPL</string></dict></plist>");

        if (sign && !tool("/usr/bin/codesign", { "-s", "-", "-f", path }))
        {
            return {};
        }

        return path;
    }

    std::string folder(const std::string& name) const
    {
        const std::string text = m_root + "/src-" + name;

        base::Fs::makeDirs(text);
        return text;
    }

    // Written into an empty image: "hdiutil create -srcfolder" does the same and takes ten seconds.
    std::string image(const std::string& name) const
    {
        const std::string out = m_root + "/" + name + ".dmg";
        const std::string blank = m_root + "/" + name + "-blank.dmg";
        const std::string disk = m_root + "/" + name + "-disk";
        const char* hdiutil = "/usr/bin/hdiutil";

        base::Fs::makeDirs(disk);

        if (!tool(hdiutil,
        {
            "create", "-quiet", "-ov", "-size", "4m", "-fs", "HFS+", "-layout", "NONE", "-volname", name, blank
        }) ||
            !tool(hdiutil, { "attach", "-quiet", "-nobrowse", "-noautoopen", "-mountpoint", disk, blank }))
        {
            return {};
        }

        const bool copied = tool("/usr/bin/ditto", { folder(name), disk });
        const bool closed =
            tool(hdiutil, { "detach", "-quiet", disk }) || tool(hdiutil, { "detach", "-quiet", "-force", disk });

        return copied && closed && tool(hdiutil, { "convert", "-quiet", "-ov", "-format", "UDZO", "-o", out, blank })
                   ? out
                   : std::string();
    }

    // The usual case: one application, a link to the applications folder and something to read.
    std::string demo(const std::string& version) const
    {
        const std::string text = folder("demo-" + version);

        app(text, "Demo", "org.example.demo", version);
        writeFile(text + "/Read Me.txt", "Drag Demo to Applications.");

        std::error_code ec;

        std::filesystem::create_symlink("/Applications", text + "/Applications", ec);
        return image("demo-" + version);
    }

private:
    std::string m_root;
};

} // namespace updraft::test
