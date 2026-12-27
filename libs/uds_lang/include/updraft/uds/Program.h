// +--------------------------------------------------------------------------------------------------+
// | File:        Program.h                                                                           |
// | Description: A compiled install script, written in the oldest format that can describe it so     |
// |              that older setups refuse it.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/uds/ActivationIR.h"
#include "updraft/uds/Function.h"
#include "updraft/uds/PageIR.h"
#include "updraft/uds/RequirementIR.h"
#include "updraft/uds/SectionIR.h"
#include "updraft/uds_lang/Export.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT Program
{
    // The newest format this build reads. A program is written with the lowest format that can describe it
    // (requiredFormat()): features an older setup must not silently skip raise it, so that setup refuses the package
    // ("unsupported script format 2") instead of installing without them.
    //   1: everything up to wizard branding, LangString and custom pages (cosmetic when ignored)
    //   2: Requires (prerequisites) and Activation (licensing)
    //   3: $APPDIR
    //   4: Requires memory
    static constexpr int kFormat = 4;
    int requiredFormat() const;
    int minFormat = 1; // raised by the compiler for features the runtime must know; kept when a program is read back

    std::string target; // "macos-arm64"
    std::string product;
    std::string name;
    std::string version;
    std::string execLevel = "user";
    std::string installDir;
    std::vector<std::string> vars; // user-declared variables (UPPERCASE)
    std::vector<std::string> sources;
    std::vector<PageIR> pages;
    // Wizard branding (`WizardIcon`, `WizardImage`, `WizardColor`): image paths are relative to the payload, the colour
    // is #RRGGBB. Empty = the wizard's neutral defaults.
    std::string wizardIcon;
    std::string wizardImage;
    std::string wizardColor;
    std::string macBundleId; // MacBundleId "com.acme.studio": the setup app's CFBundleIdentifier (updraftctl macapp)
    ActivationIR activation;
    std::vector<RequirementIR> requirements;
    // `LangString NAME lang "text" ...`: NAME is also a declared variable; the run picks the text for its language.
    std::map<std::string, std::map<std::string, std::string>> langStrings; // NAME -> language -> text
    std::vector<SectionIR> sections;
    std::vector<Function> functions;

    base::Json toJson() const;

    std::string dump() const { return toJson().dump(); } // the ".udsc" text

    // Text of a LangString for `language` ("pt_BR"): exact, then base ("pt"), then "en", then the first defined.
    // `name` is ASCII, as script variable names are.
    std::string langText(const std::string& name, const std::string& language) const;
    // `text` with LangString references expanded and $$ / escapes resolved; other references stay as written.
    std::string expandLangText(const std::string& text, const std::string& language) const;
    static std::optional<Program> fromJson(const base::Json& o, std::string* err = nullptr);
    static std::optional<Program> parse(std::string_view udsc, std::string* err = nullptr);

    std::string os() const { return family(target); } // "macos" of "macos-arm64" and "macosx-ppc"

    // windows, macos or linux: what a script's ${IsWindows} means. Old systems belong to the one they were before.
    static std::string family(std::string_view platform);
    static bool forOldSystem(std::string_view platform); // one of those with a client of their own
    int functionIndex(std::string_view name) const;      // case-insensitive (Unicode simple folding), -1 if absent
    int instructionCount() const;

    static base::Json codeJson(const std::vector<Instr>& c);
    static bool readCode(const base::Json& a, std::vector<Instr>* out, int fnCount, int nSources, std::string* err);
    static base::Json fieldJson(const FieldIR& f);
    static base::Json pageJson(const PageIR& p);
    static base::Json requirementJson(const RequirementIR& r);
    static base::Json activationJson(const ActivationIR& a);
    static PageIR pageFrom(const base::Json& po);
    static ActivationIR activationFrom(const base::Json& a);
    static RequirementIR requirementFrom(const base::Json& r);

private:
    static bool inRange(const Instr& instr, int instrCount, int fnCount, int nSources); // what it points to
    static base::Json sectionJson(const SectionIR& section);
    base::Json wizardJson() const;
    base::Json langStringsJson() const;
    bool readSections(const base::Json& all, int functionCount, std::string* err);
};

} // namespace updraft::uds
