// Native Windows: a Start Menu shortcut and a file association written by the real backends (IShellLink, registry),
// read back through the Windows APIs, then uninstalled. Per-user only (HKCU, this user's Start Menu), with a made-up
// extension, and everything is removed at the end. Built only with UPDRAFT_WINDOWS_SUPPORT=ON.
// Not yet compiled or run: written for the GitHub Actions Windows runner.
#include "updraft/base/Text.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"

#include "Test.h"
#include "Files.h"
#include "TextOps.h"
#include "Utility.h"

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::uds;

namespace
{

// The Windows APIs the suite reads back through, on UTF-8 strings.
class Win
{
public:
    static std::wstring wide(const std::string& s)
    {
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring out(n > 0 ? n - 1 : 0, L'\0');

        if (n > 1)
        {
            MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
        }

        return out;
    }

    static std::string utf8(const wchar_t* w)
    {
        const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
        std::string out(n > 0 ? n - 1 : 0, '\0');

        if (n > 1)
        {
            WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
        }

        return out;
    }

    static std::string regString(HKEY root, const std::string& key, const std::string& name, bool* found = nullptr)
    {
        wchar_t buf[1024];
        DWORD size = sizeof(buf);
        const std::wstring k = wide(key), n = wide(name);
        const LSTATUS s = RegGetValueW(root, k.c_str(), name.empty() ? nullptr : n.c_str(),
                                       RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, buf, &size);

        if (found)
        {
            *found = s == ERROR_SUCCESS;
        }

        return s == ERROR_SUCCESS ? utf8(buf) : std::string();
    }

    static bool regKeyExists(HKEY root, const std::string& key)
    {
        HKEY h = nullptr;
        const bool ok = RegOpenKeyExW(root, wide(key).c_str(), 0, KEY_READ, &h) == ERROR_SUCCESS;

        if (h)
        {
            RegCloseKey(h);
        }

        return ok;
    }

    struct Link
    {
        std::string target, args, icon;
    };

    static bool readShortcut(const std::string& lnk, Link* out)
    {
        IShellLinkW* link = nullptr;

        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                    reinterpret_cast<void**>(&link))))
        {
            return false;
        }

        IPersistFile* file = nullptr;
        bool ok = false;

        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file))))
        {
            ok = SUCCEEDED(file->Load(wide(test::Dir::toNativeSeparators(lnk)).c_str(), STGM_READ));

            if (ok)
            {
                read(link, out);
            }

            file->Release();
        }

        link->Release();
        return ok;
    }

    static std::string assocString(ASSOCSTR what, const std::string& ext)
    {
        wchar_t buf[1024];
        DWORD size = 1024;
        const HRESULT hr = AssocQueryStringW(ASSOCF_NONE, what, wide(ext).c_str(), L"open", buf, &size);
        return SUCCEEDED(hr) ? utf8(buf) : std::string();
    }

private:
    static void read(IShellLinkW* link, Link* out)
    {
        wchar_t buf[MAX_PATH * 2];
        int iconIndex = 0;

        if (SUCCEEDED(link->GetPath(buf, MAX_PATH * 2, nullptr, SLGP_RAWPATH)))
        {
            out->target = utf8(buf);
        }

        if (SUCCEEDED(link->GetArguments(buf, MAX_PATH * 2)))
        {
            out->args = utf8(buf);
        }

        if (SUCCEEDED(link->GetIconLocation(buf, MAX_PATH * 2, &iconIndex)))
        {
            out->icon = utf8(buf);
        }
    }
};

} // namespace

class TstNativeWin
{
    test::TempDir m_dir;
    std::string tag, ext, product;

public:
    TstNativeWin()
    {
        REQUIRE(m_dir.isValid());
        REQUIRE(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
        tag = test::Uuid::createUuid().toString(test::Uuid::Id128).substr(0, 8);
        ext = ".updrafttest" + tag.substr(0, 4); // made up, so no real program's association is touched
        product = "UpdraftNative" + tag;
    }

    ~TstNativeWin() { CoUninitialize(); }

    void shortcutAndAssociationRoundTrip()
    {
        const std::string inst = test::Dir::toNativeSeparators(m_dir.filePath("app"));
        // (named placeholders: a %1 placeholder would clash with the one Windows substitutes with the file)
        std::string src =
            "Product \"PRODUCT\"\nName \"Updraft Native Test\"\nVersion \"1.0.0\"\nRequestExecutionLevel user\n"
            "Section \"s\" S /required\n"
            "  CreateShortcut \"$SMPROGRAMS\\PRODUCT\\Updraft Native Test.lnk\" \"$INSTDIR\\tool.exe\" \"--open\" /icon \"$INSTDIR\\tool.exe\" /desc \"Native test\"\n"
            "  RegisterFileAssoc \"EXT\" '\"$INSTDIR\\tool.exe\" \"%1\"' /desc \"Updraft test document\" /default\n"
            "SectionEnd\n";
        src = base::Text::replaceAll(base::Text::replaceAll(src, "PRODUCT", product), "EXT", ext);
        CompileOptions co;
        co.target = *Target::parse("windows-x64");
        const auto c = compileSource("native.uds", src, co);
        REQUIRE_MESSAGE(c.ok(), (c.diagnostics.empty() ? std::string() : c.diagnostics.front().toString()).c_str());
        RunOptions o;
        o.system = SystemContext::host();
        o.instDir = inst;
        o.backupDir = m_dir.filePath("backup");
        o.allowForeignTarget = true; // an arm64 runner runs the x64-targeted script the same way
        const RunResult r = Interpreter::run(*c.program, o);
        REQUIRE_MESSAGE(r.ok, r.error.c_str());

        // the shortcut is a real .lnk in this user's Start Menu, in its own folder
        const std::string folder = o.system.startMenuPrograms + "/" + product;
        const std::string lnk = folder + "/Updraft Native Test.lnk";
        REQUIRE(test::File::exists(lnk));
        Win::Link l;
        REQUIRE(Win::readShortcut(lnk, &l));
        UPDRAFT_COMPARE(base::Text::lower(test::Dir::fromNativeSeparators(l.target)),
                        base::Text::lower(test::Dir::fromNativeSeparators(inst + "\\tool.exe")));
        UPDRAFT_COMPARE(l.args, std::string("--open"));
        REQUIRE(base::Text::lower(test::Dir::fromNativeSeparators(l.icon)).ends_with("tool.exe"));

        // Windows resolves the extension to our ProgId and command; "Open with" and Default Apps list it
        const std::string progId = product + "." + ext.substr(1);
        UPDRAFT_COMPARE(Win::assocString(ASSOCSTR_PROGID, ext), progId);
        const std::string command = Win::assocString(ASSOCSTR_COMMAND, ext);
        REQUIRE_MESSAGE(test::TextOps::containsIgnoreCase(command, "tool.exe"), command.c_str());
        bool found = false;
        Win::regString(HKEY_CURRENT_USER, "Software\\Classes\\" + ext + "\\OpenWithProgids", progId, &found);
        REQUIRE(found);
        UPDRAFT_COMPARE(Win::regString(HKEY_CURRENT_USER, "Software\\RegisteredApplications", "Updraft Native Test"),
                        "Software\\" + product + "\\Capabilities");
        UPDRAFT_COMPARE(
            Win::regString(HKEY_CURRENT_USER, "Software\\" + product + "\\Capabilities\\FileAssociations", ext),
            progId);
        REQUIRE(
            (r.followUps == std::vector<std::string>
            {
                "default-apps ms-settings:defaultapps?registeredAppUser=Updraft%20Native%20Test"
            }));

        // uninstall leaves nothing behind
        o.backupDir = m_dir.filePath("backup2");
        const RunResult u = Interpreter::uninstall(*c.program, r.installLog, o);
        REQUIRE_MESSAGE(u.ok, u.error.c_str());
        REQUIRE(!test::File::exists(lnk));
        REQUIRE(!test::File::exists(folder));
        REQUIRE(!Win::regKeyExists(HKEY_CURRENT_USER, "Software\\Classes\\" + ext));
        REQUIRE(!Win::regKeyExists(HKEY_CURRENT_USER, "Software\\Classes\\" + progId));
        REQUIRE(!Win::regKeyExists(HKEY_CURRENT_USER, "Software\\" + product));
        Win::regString(HKEY_CURRENT_USER, "Software\\RegisteredApplications", "Updraft Native Test", &found);
        REQUIRE(!found);
    }
};

UPDRAFT_CASE(TstNativeWin, shortcutAndAssociationRoundTrip)
