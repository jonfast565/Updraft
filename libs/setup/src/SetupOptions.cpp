#include "updraft/setup/SetupOptions.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <cctype>
#include <filesystem>
#include <fstream>

namespace updraft::setup {

using base::Text;

uds::SystemContext SetupOptions::system() const
{
    if (systemOverride) return *systemOverride;
    return sandbox.empty() ? uds::SystemContext::host() : uds::SystemContext::sandbox(sandbox);
}

std::string SetupOptions::usage()
{
    return "usage: updraft-setup [options]\n"
           "  /S, --silent            no UI; message boxes take their /SD defaults\n"
           "  /D=DIR, --dir DIR       install directory (as the last argument, /D= may contain spaces)\n"
           "  --package FILE          install this .upkg (default: the package embedded in this executable)\n"
           "  --sha256 HEX            refuse the package unless it has this SHA-256\n"
           "  --public-key KEY|FILE   publisher key (base64) to check the package signature with (installers with a\n"
           "                          built-in key ignore no signature and accept no other key)\n"
           "  --signature FILE        package signature (default: PACKAGE.sig, or the one embedded in this installer)\n"
           "  --lang xx | /LANG=xx    language for LangString texts and the wizard (default: system locale)\n"
           "  /PAGE.id.VAR=value      answer field VAR of custom page `id` (checked against the script)\n"
           "  --set NAME=VALUE        answer a custom page field (repeatable; unanswered fields use their defaults)\n"
           "  --sections a,b          install only these sections (required ones are always installed)\n"
           "  --dry-run               describe what would happen without changing anything\n"
           "  --log FILE              append the install log to FILE\n"
           "  --verbose               with /S: print every step on stderr\n"
           "  --uninstall [DIR]       remove an installation made by this tool\n"
           "  --modify DIR            change which components of an installation are installed (with /S: --sections)\n"
           "  --repair DIR            install again over an installation with the choices it was made with\n"
           "  --help\n";
}

std::string SetupOptions::builtInPublicKey()
{
#ifdef UPDRAFT_SETUP_PUBLIC_KEY
    return UPDRAFT_SETUP_PUBLIC_KEY;
#else
    return {};
#endif
}

bool SetupOptions::resolveTrustAnchor(const std::string &builtIn, const std::string &given, std::string *key, std::string *err)
{
    std::string g = Text::trimmedUnicode(given);
    std::error_code ec;
    if (!g.empty() && std::filesystem::is_regular_file(base::Fs::path(given), ec)) {
        std::ifstream f(base::Fs::path(given), std::ios::binary);
        if (!f) { *err = "cannot read the key file " + given; return false; }
        std::string head(4096, '\0');
        f.read(head.data(), std::streamsize(head.size()));
        head.resize(std::size_t(f.gcount()));
        g = Text::trimmed(head);
    }
    const std::string b = Text::trimmedUnicode(builtIn);
    if (!b.empty()) {
        if (!g.empty() && g != b) { *err = "this installer only trusts its built-in publisher key; --public-key may not replace it"; return false; }
        *key = b;
        return true;
    }
    *key = g;
    return true;
}

// One pass over the arguments; each option is one entry of a table of handlers.
class SetupOptions::Parser {
public:
    explicit Parser(const std::vector<std::string> &args) : m_args(args) {}

    SetupOptions run()
    {
        for (m_i = 0; m_i < m_args.size() && m_o.error.empty(); ++m_i) one(m_args[m_i]);
        const int modes = int(m_o.uninstall) + int(!m_o.modifyDir.empty()) + int(!m_o.repairDir.empty());
        if (m_o.error.empty() && modes > 1) m_o.error = "--uninstall, --modify and --repair cannot be combined";
        return std::move(m_o);
    }

private:
    // The NSIS prefixes are ASCII and no other code point case-folds to their letters, so ASCII folding matches Qt's.
    static bool startsWithNoCase(const std::string &s, std::string_view prefix)
    {
        return s.size() >= prefix.size() && Text::lower(s.substr(0, prefix.size())) == Text::lower(prefix);
    }

    std::string value(const std::string &name)
    {
        if (m_i + 1 >= m_args.size()) { m_o.error = name + " needs a value"; return {}; }
        return m_args[++m_i];
    }

    void one(const std::string &a)
    {
        if (Text::equalsIgnoreCase(a, "/S") || a == "--silent") m_o.silent = true;
        else if (startsWithNoCase(a, "/D=")) restIsDir(a);
        else if (startsWithNoCase(a, "/LANG=")) m_o.language = a.substr(6);
        else if (startsWithNoCase(a, "/PAGE.")) pageAnswer(a);
        else if (a == "-h" || a == "/?") m_o.help = true;
        else if (const auto it = kFlags.find(a); it != kFlags.end()) (this->*it->second)(a);
        else m_o.error = "unknown argument '" + a + "'";
    }

    // NSIS: everything after /D= (to the end of the command line) is the directory, spaces included.
    void restIsDir(const std::string &a)
    {
        std::vector<std::string> rest{a.substr(3)};
        while (m_i + 1 < m_args.size()) rest.push_back(m_args[++m_i]);
        m_o.instDir = Text::join(rest, " ");
    }

    void set(const std::string &a)
    {
        const std::string kv = value(a);
        const std::size_t eq = kv.find('=');
        if (eq == 0 || eq == std::string::npos) { m_o.error = "--set expects NAME=VALUE"; return; }
        m_o.vars[Text::upperUnicode(kv.substr(0, eq))] = kv.substr(eq + 1);
    }

    static bool validVar(std::string_view v)
    {
        if (v.empty() || std::isdigit(static_cast<unsigned char>(v[0]))) return false;
        for (const char c : v)
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
        return true;
    }

    // key=value split at the first '=' (ids and names never contain one); the page id may contain dots, so the
    // variable is what follows the last dot of the key
    void pageAnswer(const std::string &a)
    {
        const std::size_t eq = a.find('=');
        const std::string key = eq == std::string::npos ? std::string() : a.substr(6, eq - 6);
        const std::size_t dot = key.rfind('.');
        if (eq == std::string::npos || dot == 0 || dot == std::string::npos || !validVar(key.substr(dot + 1))) {
            m_o.error = "expected /PAGE.<page id>.<VAR>=value, got '" + a + "'";
            return;
        }
        m_o.pageAnswers.push_back(PageAnswer{key.substr(0, dot), Text::upperUnicode(key.substr(dot + 1)), a.substr(eq + 1)});
    }

    void sha256(const std::string &a)
    {
        m_o.expectedSha256 = Text::lowerUnicode(value(a));
        if (!m_o.error.empty()) return;
        const bool hex = m_o.expectedSha256.size() == 64
            && m_o.expectedSha256.find_first_not_of("0123456789abcdef") == std::string::npos;
        if (!hex) m_o.error = "--sha256 expects 64 hex digits";
    }

    void sections(const std::string &a)
    {
        for (const std::string &s : Text::split(value(a), ','))
            if (!s.empty()) m_o.sections.push_back(s);
        m_o.sectionsGiven = true;
    }

    void uninstall(const std::string &)
    {
        m_o.uninstall = true;
        const std::string next = m_i + 1 < m_args.size() ? m_args[m_i + 1] : std::string();
        const bool isFlag = next.starts_with('-') || Text::equalsIgnoreCase(next, "/S") || startsWithNoCase(next, "/D=");
        if (!next.empty() && !isFlag) m_o.uninstallDir = m_args[++m_i];
    }

    void dir(const std::string &a) { m_o.instDir = value(a); }
    void lang(const std::string &a) { m_o.language = value(a); }
    void package(const std::string &a) { m_o.package = value(a); }
    void publicKey(const std::string &a) { m_o.publicKey = value(a); }
    void signature(const std::string &a) { m_o.signatureFile = value(a); }
    void log(const std::string &a) { m_o.logFile = value(a); }
    void sandbox(const std::string &a) { m_o.sandbox = value(a); }
    void modify(const std::string &a) { m_o.modifyDir = value(a); }
    void repair(const std::string &a) { m_o.repairDir = value(a); }
    void dryRun(const std::string &) { m_o.dryRun = true; }
    void verbose(const std::string &) { m_o.verbose = true; }
    void foreign(const std::string &) { m_o.allowForeignTarget = true; }
    void elevated(const std::string &) { m_o.elevated = true; }
    void help(const std::string &) { m_o.help = true; }

    using Handler = void (Parser::*)(const std::string &);
    static inline const std::map<std::string, Handler, std::less<>> kFlags = {
        {"--dir", &Parser::dir}, {"--lang", &Parser::lang}, {"--set", &Parser::set}, {"--package", &Parser::package},
        {"--public-key", &Parser::publicKey}, {"--signature", &Parser::signature}, {"--sha256", &Parser::sha256},
        {"--sections", &Parser::sections}, {"--dry-run", &Parser::dryRun}, {"--verbose", &Parser::verbose},
        {"--log", &Parser::log}, {"--sandbox", &Parser::sandbox}, {"--allow-foreign-target", &Parser::foreign},
        {"--elevated", &Parser::elevated}, {"--uninstall", &Parser::uninstall}, {"--modify", &Parser::modify},
        {"--repair", &Parser::repair}, {"--help", &Parser::help},
    };

    const std::vector<std::string> &m_args;
    std::size_t m_i = 0;
    SetupOptions m_o;
};

SetupOptions SetupOptions::parse(const std::vector<std::string> &args) { return Parser(args).run(); }

} // namespace updraft::setup
