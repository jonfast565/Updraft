#include "updraft/uds/Program.h"

#include "ProgramJson.h"
#include "updraft/base/Text.h"
#include "updraft/uds/ActivationIR.h"
#include "updraft/uds/FieldIR.h"
#include "updraft/uds/Function.h"
#include "updraft/uds/Instr.h"
#include "updraft/uds/PageIR.h"
#include "updraft/uds/RequirementIR.h"
#include "updraft/uds/SectionIR.h"
#include "updraft/uds/Strings.h"

#include <algorithm>

namespace updraft::uds
{

using base::Json;

Json Program::codeJson(const std::vector<Instr>& c)
{
    Json array = Json::Array{};

    for (const Instr& i : c)
    {
        array.push(i.toJson());
    }

    return array;
}

bool Program::readCode(const Json& a, std::vector<Instr>* out, int fnCount, int nSources, std::string* err)
{
    const int n = int(a.size());
    for (const Json& v : a.array())
    {
        auto instr = Instr::fromJson(v, err);

        if (!instr)
        {
            return false;
        }

        const bool ok = inRange(*instr, n, fnCount, nSources);

        if (!ok && err)
        {
            *err = "instruction target out of range (op " + instr->op + ")";
        }

        if (!ok)
        {
            return false;
        }

        out->push_back(std::move(*instr));
    }

    return true;
}

bool Program::inRange(const Instr& instr, int instrCount, int fnCount, int nSources)
{
    if (instr.file < 0 || instr.file >= std::max(1, nSources))
    {
        return false;
    }

    if (instr.op == "__jmp" || instr.op == "__jf")
    {
        return instr.target >= 0 && instr.target <= instrCount;
    }

    return instr.op != "Call" || (instr.target >= 0 && instr.target < fnCount);
}

Json Program::fieldJson(const FieldIR& f)
{
    Json fo = Json::Object{};

    fo.set("kind", f.kind)
        .set("var", f.var)
        .set("label", f.label)
        .set("def", f.def)
        .set("pattern", f.pattern)
        .set("options", ProgramJson::strArray(f.options))
        .set("required", f.required);

    if (!f.showIf.empty())
    {
        fo.set("if", f.showIf); // only when used: older programs stay byte-identical
    }

    return fo;
}

Json Program::pageJson(const PageIR& p)
{
    Json po = Json::Object{};

    po.set("type", p.type).set("args", ProgramJson::strArray(p.args));

    if (p.type != "custom")
    {
        return po;
    }

    Json fl = Json::Array{};

    for (const FieldIR& f : p.fields)
    {
        fl.push(fieldJson(f));
    }

    po.set("id", p.id).set("title", p.title).set("fields", fl);

    if (!p.validate.empty())
    {
        po.set("validate", p.validate);
    }

    return po;
}

Json Program::requirementJson(const RequirementIR& r)
{
    Json object = Json::Object{};

    object.set("kind", r.kind).set("args", ProgramJson::strArray(r.args)).set("file", r.file).set("line", r.line);

    if (!r.dir.empty())
    {
        object.set("dir", r.dir);
    }

    if (!r.installer.empty())
    {
        object.set("installer", r.installer);
    }

    if (!r.installerArgs.empty())
    {
        object.set("installer_args", r.installerArgs);
    }

    if (!r.detect.empty())
    {
        object.set("detect", r.detect);
    }

    if (!r.section.empty())
    {
        object.set("section", r.section);
    }

    return object;
}

Json Program::activationJson(const ActivationIR& a)
{
    Json object = Json::Object{};

    object.set("url", a.url)
        .set("page", a.page)
        .set("key", a.keyVar)
        .set("out", ProgramJson::strArray(a.outVars))
        .set("timeout", a.timeoutSec)
        .set("offline", a.offlineAllowed);

    if (!a.deactivateUrl.empty())
    {
        object.set("deactivate", a.deactivateUrl);
    }

    return object;
}

PageIR Program::pageFrom(const Json& po)
{
    PageIR pg
    {
        ProgramJson::str(po["type"]),
        ProgramJson::strs(po["args"]),
        ProgramJson::str(po["id"]),
        ProgramJson::str(po["title"]),
        {},
        ProgramJson::str(po["validate"])
    };

    for (const Json& fo : po["fields"].array())
    {
        pg.fields.push_back(
        {
            ProgramJson::str(fo["kind"]), ProgramJson::str(fo["var"]), ProgramJson::str(fo["label"]),
            ProgramJson::str(fo["def"]), ProgramJson::str(fo["pattern"]), ProgramJson::strs(fo["options"]),
            fo["required"].asBool(), ProgramJson::str(fo["if"])
        });
    }

    return pg;
}

ActivationIR Program::activationFrom(const Json& a)
{
    return
    {
        ProgramJson::str(a["url"]), ProgramJson::str(a["page"]), ProgramJson::str(a["key"]),
        ProgramJson::strs(a["out"]), ProgramJson::num(a["timeout"], 20), a["offline"].asBool(),
        ProgramJson::str(a["deactivate"])
    };
}

RequirementIR Program::requirementFrom(const Json& r)
{
    return
    {
        ProgramJson::str(r["kind"]), ProgramJson::strs(r["args"]), ProgramJson::str(r["dir"]),
        ProgramJson::str(r["installer"]), ProgramJson::str(r["installer_args"]), ProgramJson::str(r["detect"]),
        ProgramJson::str(r["section"]), ProgramJson::num(r["file"], -1), ProgramJson::num(r["line"])
    };
}

Json Program::sectionJson(const SectionIR& section)
{
    return Json(Json::Object{})
        .set("name", section.name)
        .set("id", section.id)
        .set("optional", section.optional)
        .set("required", section.required)
        .set("code", codeJson(section.code));
}

Json Program::wizardJson() const
{
    Json object = Json::Object{};

    if (!wizardIcon.empty())
    {
        object.set("icon", wizardIcon);
    }

    if (!wizardImage.empty())
    {
        object.set("image", wizardImage);
    }

    if (!wizardColor.empty())
    {
        object.set("color", wizardColor);
    }

    return object;
}

Json Program::langStringsJson() const
{
    Json strings = Json::Object{};

    for (const auto& [name, languages] : langStrings)
    {
        Json texts = Json::Object{};

        for (const auto& [language, text] : languages)
        {
            texts.set(language, text);
        }

        strings.set(name, texts);
    }

    return strings;
}

Json Program::toJson() const
{
    Json pageList = Json::Array{};
    Json sectionList = Json::Array{};
    Json functionList = Json::Array{};

    for (const PageIR& page : pages)
    {
        pageList.push(pageJson(page));
    }

    for (const SectionIR& section : sections)
    {
        sectionList.push(sectionJson(section));
    }

    for (const Function& function : functions)
    {
        functionList.push(Json(Json::Object{}).set("name", function.name).set("code", codeJson(function.code)));
    }

    Json root = Json::Object{};

    root.set("format", requiredFormat())
        .set("target", target)
        .set("product", product)
        .set("name", name)
        .set("version", version)
        .set("exec_level", execLevel)
        .set("install_dir", installDir)
        .set("vars", ProgramJson::strArray(vars))
        .set("sources", ProgramJson::strArray(sources))
        .set("pages", pageList)
        .set("sections", sectionList)
        .set("functions", functionList);

    // the rest only when used, so programs without them stay byte-identical
    if (!wizardIcon.empty() || !wizardImage.empty() || !wizardColor.empty())
    {
        root.set("wizard", wizardJson());
    }

    if (!macBundleId.empty())
    {
        root.set("mac_bundle_id", macBundleId);
    }

    if (!requirements.empty())
    {
        Json list = Json::Array{};

        for (const RequirementIR& requirement : requirements)
        {
            list.push(requirementJson(requirement));
        }

        root.set("requires", list);
    }

    if (activation.enabled())
    {
        root.set("activation", activationJson(activation));
    }

    if (!langStrings.empty())
    {
        root.set("lang_strings", langStringsJson());
    }

    return root;
}

int Program::requiredFormat() const
{
    return std::max(minFormat, !requirements.empty() || activation.enabled() ? 2 : 1);
}

std::optional<Program> Program::parse(std::string_view udsc, std::string* err)
{
    const auto doc = Json::parse(udsc, err);

    if (!doc)
    {
        return std::nullopt;
    }

    return fromJson(*doc, err);
}

bool Program::readSections(const Json& all, int functionCount, std::string* err)
{
    for (const Json& so : all.array())
    {
        SectionIR s
        {
            ProgramJson::str(so["name"]),
            ProgramJson::str(so["id"]),
            so["optional"].asBool(),
            so["required"].asBool(),
            {}
        };

        if (!readCode(so["code"], &s.code, functionCount, int(sources.size()), err))
        {
            return false;
        }

        sections.push_back(std::move(s));
    }

    return true;
}

std::optional<Program> Program::fromJson(const Json& o, std::string* err)
{
    if (const int number = ProgramJson::num(o["format"]); number < 1 || number > kFormat)
    {
        if (err)
        {
            *err = "unsupported script format " + std::to_string(number);
        }

        return std::nullopt;
    }

    Program program;
    program.minFormat =
        ProgramJson::num(o["format"]); // what it was written as: re-writing it must not lower the number
    program.target = ProgramJson::str(o["target"]);
    program.product = ProgramJson::str(o["product"]);
    program.name = ProgramJson::str(o["name"]);
    program.version = ProgramJson::str(o["version"]);
    program.execLevel = ProgramJson::str(o["exec_level"]);
    program.installDir = ProgramJson::str(o["install_dir"]);
    program.vars = ProgramJson::strs(o["vars"]);
    program.sources = ProgramJson::strs(o["sources"]);
    program.wizardIcon = ProgramJson::str(o["wizard"]["icon"]);
    program.wizardImage = ProgramJson::str(o["wizard"]["image"]);
    program.wizardColor = ProgramJson::str(o["wizard"]["color"]);
    program.macBundleId = ProgramJson::str(o["mac_bundle_id"]);
    program.activation = activationFrom(o["activation"]);

    for (const Json& r : o["requires"].array())
    {
        program.requirements.push_back(requirementFrom(r));
    }

    for (const auto& [n, per] : o["lang_strings"].object())
    {
        for (const auto& [lang, text] : per.object())
        {
            program.langStrings[n][lang] = text.asString();
        }
    }

    for (const Json& pg : o["pages"].array())
    {
        program.pages.push_back(pageFrom(pg));
    }

    const Json& fns = o["functions"];

    for (const Json& v : fns.array())
    {
        program.functions.push_back({ ProgramJson::str(v["name"]), {} });
    }

    for (std::size_t i = 0; i < fns.size(); ++i)
    {
        if (!readCode(fns[i]["code"], &program.functions[i].code, int(fns.size()), int(program.sources.size()), err))
        {
            return std::nullopt;
        }
    }

    if (!program.readSections(o["sections"], int(fns.size()), err))
    {
        return std::nullopt;
    }

    return program;
}

std::string Program::family(std::string_view platform)
{
    const std::string os(platform.substr(0, platform.find('-')));

    if (os == "windows9x" || os == "windowsnt")
    {
        return "windows";
    }

    return os == "macosx" || os == "macos9" ? "macos" : os;
}

bool Program::forOldSystem(std::string_view platform)
{
    const std::string_view os = platform.substr(0, platform.find('-'));

    return family(platform) != os || os == "riscos";
}

int Program::functionIndex(std::string_view n) const
{
    for (int i = 0; i < int(functions.size()); ++i)
    {
        if (base::Text::equalsIgnoreCase(functions[i].name, n))
        {
            return i;
        }
    }

    return -1;
}

int Program::instructionCount() const
{
    int n = 0;

    for (const auto& s : sections)
    {
        n += int(s.code.size());
    }

    for (const auto& f : functions)
    {
        n += int(f.code.size());
    }

    return n;
}

std::string Program::langText(const std::string& name, const std::string& language) const
{
    std::string upper(name);

    for (char& ch : upper)
    {
        if (ch >= 'a' && ch <= 'z')
        {
            ch = char(ch - 'a' + 'A');
        }
    }

    const auto it = langStrings.find(upper);

    if (it == langStrings.end())
    {
        return {};
    }

    std::string replaced = base::Text::replaceAll(base::Text::lowerUnicode(language), "_", "-");
    for (;;)
    {
        const auto found = replaced.empty() ? it->second.end() : it->second.find(replaced);
        if (found != it->second.end())
        {
            return found->second;
        }

        const std::size_t dash = replaced.rfind('-');

        if (dash == std::string::npos)
        {
            break;
        }

        replaced.resize(dash);
    }

    if (const auto en = it->second.find("en"); en != it->second.end())
    {
        return en->second;
    }

    return it->second.empty() ? std::string() : it->second.begin()->second;
}

std::string Program::expandLangText(const std::string& text, const std::string& language) const
{
    const auto lookup = [&](const std::string& n) -> std::optional<std::string>
    {
        return langStrings.contains(n) ? langText(n, language) : "$" + n;
    };

    const auto interpolate = Strings::interpolate(text, lookup, nullptr);

    return interpolate.value_or(text);
}

} // namespace updraft::uds
