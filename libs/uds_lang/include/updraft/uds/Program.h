#pragma once
#include "updraft/uds_lang/Export.h"
#include "updraft/base/Json.h"
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds {

// Compiled script (".udsc"): versioned JSON, flat instruction lists, all control flow lowered to jumps.
// Compiled for one target platform; platform branches that do not apply are not present.
struct UPDRAFT_UDS_LANG_EXPORT Instr {
    std::string op;                          // canonical op name ("File", "StrCpy", "__jf", "__jmp", "Call", "Return", ...)
    std::vector<std::string> args;           // uninterpolated; output-variable args hold the bare UPPERCASE name; label args hold the target index ("" = none)
    std::map<std::string, std::vector<std::string>> flags;   // lower-case flag name -> values
    base::Json data;                         // File: array of entries; __jf: condition tree
    int target = -1;                         // __jmp/__jf: instruction index, Call: function index
    int line = 0;
    int file = 0;                            // index into Program::sources
    bool nofail = false;

    base::Json toJson() const;
    static std::optional<Instr> fromJson(const base::Json &o, std::string *err);
};

struct UPDRAFT_UDS_LANG_EXPORT Function {
    std::string name;
    std::vector<Instr> code;
};

struct UPDRAFT_UDS_LANG_EXPORT SectionIR {
    std::string name;
    std::string id;
    bool optional = false;   // /o: not selected by default
    bool required = false;   // /required: always selected
    std::vector<Instr> code;
};

// One input of a `Page custom`: `Field <kind> VAR "label" ["default"] [/required] [/pattern "re"] [/options "a|b"] [/if CHECKVAR]`.
struct UPDRAFT_UDS_LANG_EXPORT FieldIR {
    std::string kind;                  // text | check | dir | combo | radio
    std::string var;                   // declared script variable (UPPERCASE) that receives the value
    std::string label;
    std::string def;                   // default (may use $VARS; expanded when the run starts)
    std::string pattern;               // text: the value must match this regular expression (whole value)
    std::vector<std::string> options;  // combo / radio choices
    bool required = false;             // non-empty (checkboxes: must be ticked)
    std::string showIf;                // a check field earlier on the page: this one applies (is shown, checked) only while it is ticked
};

struct UPDRAFT_UDS_LANG_EXPORT PageIR {
    std::string type;
    std::vector<std::string> args;
    std::string id;                    // custom pages: unique id
    std::string title;
    std::vector<FieldIR> fields;
    std::string validate;              // custom pages: Function run when the user leaves the page; `Abort "text"` keeps it open
};

// Shared by the wizard and the silent runner: returns false with a user-readable reason when `value` is not
// acceptable for `f`. `*normalized` receives the stored form (checkboxes become "1" / "0"). Text is UTF-8.
UPDRAFT_UDS_LANG_EXPORT bool validateField(const FieldIR &f, const std::string &value, std::string *normalized, std::string *why);

// `Activation "url" /page id /key VAR [/out "A|B"] [/pubkey "base64"] [/timeout s] [/offline allow|deny]`: the license
// key entered on a custom page is checked with the publisher's server before anything is installed.
struct UPDRAFT_UDS_LANG_EXPORT ActivationIR {
    std::string url;                   // https (http only for localhost / 127.0.0.1: tests and local servers)
    std::string page;                  // custom page id that holds the key
    std::string keyVar;                // its field variable with the key
    std::vector<std::string> outVars;  // declared variables the server may fill ("values" in the answer)
    std::string publicKey;             // base64 Ed25519: answers must be signed with the matching key (empty = not checked)
    int timeoutSec = 20;
    bool offlineAllowed = false;       // unreachable server: install anyway, $ACTIVATION = "offline"
    std::string deactivateUrl;         // /deactivate: uninstall frees this computer's seat there ("" = not)
    bool enabled() const { return !url.empty(); }
};

// `Requires KIND ...`: checked before the first op; an unmet one stops the install (or, for a runtime with /installer,
// runs that installer first).
struct UPDRAFT_UDS_LANG_EXPORT RequirementIR {
    std::string kind;               // os | diskspace | memory | runtime | command | check
    std::vector<std::string> args;  // os: "windows>=10.0.19041"... (any of); diskspace, memory: bytes; runtime: name [version];
                                    // command: name [version]; check: function name
    std::string dir;                // diskspace /dir (script text, expanded at run time; default $INSTDIR)
    std::string installer;          // runtime /installer: payload-relative path
    std::string installerArgs;      // runtime /args
    std::string detect;             // runtime/command /detect: command whose output holds the version
    int file = -1, line = 0;
};

struct UPDRAFT_UDS_LANG_EXPORT Program {
    // The newest format this build reads. A program is written with the lowest format that can describe it
    // (requiredFormat()): features an older setup must not silently skip raise it, so that setup refuses the package
    // ("unsupported script format 2") instead of installing without them.
    //   1: everything up to wizard branding, LangString and custom pages (cosmetic when ignored)
    //   2: Requires (prerequisites) and Activation (licensing)
    //   3: $APPDIR
    //   4: Requires memory
    static constexpr int kFormat = 4;
    int requiredFormat() const;
    int minFormat = 1;       // raised by the compiler for features the runtime must know; kept when a program is read back

    std::string target;                // "macos-arm64"
    std::string product;
    std::string name;
    std::string version;
    std::string execLevel = "user";
    std::string installDir;
    std::vector<std::string> vars;     // user-declared variables (UPPERCASE)
    std::vector<std::string> sources;
    std::vector<PageIR> pages;
    // Wizard branding (`WizardIcon`, `WizardImage`, `WizardColor`): image paths are relative to the payload, the colour
    // is #RRGGBB. Empty = the wizard's neutral defaults.
    std::string wizardIcon, wizardImage, wizardColor;
    std::string macBundleId;           // MacBundleId "com.acme.studio": the setup app's CFBundleIdentifier (updraftctl macapp)
    ActivationIR activation;
    std::vector<RequirementIR> requirements;
    // `LangString NAME lang "text" ...`: NAME is also a declared variable; the run picks the text for its language.
    std::map<std::string, std::map<std::string, std::string>> langStrings;   // NAME -> language -> text
    std::vector<SectionIR> sections;
    std::vector<Function> functions;

    base::Json toJson() const;
    std::string dump() const { return toJson().dump(); }   // the ".udsc" text
    // Text of a LangString for `language` ("pt_BR"): exact, then base ("pt"), then "en", then the first defined.
    // `name` is ASCII, as script variable names are.
    std::string langText(const std::string &name, const std::string &language) const;
    // `text` with LangString references expanded and $$ / escapes resolved; other references stay as written.
    std::string expandLangText(const std::string &text, const std::string &language) const;
    static std::optional<Program> fromJson(const base::Json &o, std::string *err = nullptr);
    static std::optional<Program> parse(std::string_view udsc, std::string *err = nullptr);

    std::string os() const { return family(target); }   // "macos" of "macos-arm64" and "macosx-ppc"
    // windows, macos or linux: what a script's ${IsWindows} means. Old systems belong to the one they were before.
    static std::string family(std::string_view platform);
    static bool forOldSystem(std::string_view platform);   // one of those with a client of their own
    int functionIndex(std::string_view name) const;   // case-insensitive (Unicode simple folding), -1 if absent
    int instructionCount() const;
};

} // namespace updraft::uds
