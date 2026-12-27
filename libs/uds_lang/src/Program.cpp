#include "updraft/uds/Program.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

#include <algorithm>
#include <limits>

namespace updraft::uds
{

using base::Json;

namespace
{

// Reading follows the Qt reader it replaced: a missing or mistyped member is the type's empty value (or the default).
std::string str(const Json& v)
{
    return v.asString();
}

std::vector<std::string> strs(const Json& v)
{
    std::vector<std::string> l;

    for (const Json& x : v.array())
    {
        l.push_back(x.asString());
    }

    return l;
}

int num(const Json& v, int def = 0)
{
    const auto n = v.integer();
    return n && *n >= std::numeric_limits<int>::min() && *n <= std::numeric_limits<int>::max() ? int(*n) : def;
}

Json strArray(const std::vector<std::string>& v)
{
    Json a = Json::Array{};

    for (const std::string& s : v)
    {
        a.push(s);
    }

    return a;
}

Json codeJson(const std::vector<Instr>& c)
{
    Json a = Json::Array{};

    for (const Instr& i : c)
    {
        a.push(i.toJson());
    }

    return a;
}

bool readCode(const Json& a, std::vector<Instr>* out, int fnCount, int nSources, std::string* err)
{
    const int n = int(a.size());
    for (const Json& v : a.array())
    {
        auto i = Instr::fromJson(v, err);

        if (!i)
        {
            return false;
        }

        const bool jump = i->op == "__jmp" || i->op == "__jf";
        if ((jump && (i->target < 0 || i->target > n)) ||
            (i->op == "Call" && (i->target < 0 || i->target >= fnCount)) || i->file < 0 ||
            i->file >= std::max(1, nSources))
        {
            if (err)
            {
                *err = "instruction target out of range (op " + i->op + ")";
            }

            return false;
        }

        out->push_back(std::move(*i));
    }

    return true;
}

Json fieldJson(const FieldIR& f)
{
    Json fo = Json::Object{};
    fo.set("kind", f.kind)
        .set("var", f.var)
        .set("label", f.label)
        .set("def", f.def)
        .set("pattern", f.pattern)
        .set("options", strArray(f.options))
        .set("required", f.required);

    if (!f.showIf.empty())
    {
        fo.set("if", f.showIf); // only when used: older programs stay byte-identical
    }

    return fo;
}

Json pageJson(const PageIR& p)
{
    Json po = Json::Object{};
    po.set("type", p.type).set("args", strArray(p.args));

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

Json requirementJson(const RequirementIR& r)
{
    Json o = Json::Object{};
    o.set("kind", r.kind).set("args", strArray(r.args)).set("file", r.file).set("line", r.line);

    if (!r.dir.empty())
    {
        o.set("dir", r.dir);
    }

    if (!r.installer.empty())
    {
        o.set("installer", r.installer);
    }

    if (!r.installerArgs.empty())
    {
        o.set("installer_args", r.installerArgs);
    }

    if (!r.detect.empty())
    {
        o.set("detect", r.detect);
    }

    return o;
}

Json activationJson(const ActivationIR& a)
{
    Json o = Json::Object{};
    o.set("url", a.url)
        .set("page", a.page)
        .set("key", a.keyVar)
        .set("out", strArray(a.outVars))
        .set("timeout", a.timeoutSec)
        .set("offline", a.offlineAllowed);

    if (!a.deactivateUrl.empty())
    {
        o.set("deactivate", a.deactivateUrl);
    }

    return o;
}

PageIR pageFrom(const Json& po)
{
    PageIR pg
    {
        str(po["type"]),
        strs(po["args"]),
        str(po["id"]),
        str(po["title"]),
        {},
        str(po["validate"])
    };

    for (const Json& fo : po["fields"].array())
    {
        pg.fields.push_back(
        {
            str(fo["kind"]), str(fo["var"]), str(fo["label"]), str(fo["def"]), str(fo["pattern"]), strs(fo["options"]),
            fo["required"].asBool(), str(fo["if"])
        });
    }

    return pg;
}

ActivationIR activationFrom(const Json& a)
{
    return
    {
        str(a["url"]), str(a["page"]), str(a["key"]), strs(a["out"]), num(a["timeout"], 20), a["offline"].asBool(),
        str(a["deactivate"])
    };
}

RequirementIR requirementFrom(const Json& r)
{
    return
    {
        str(r["kind"]), strs(r["args"]), str(r["dir"]), str(r["installer"]), str(r["installer_args"]), str(r["detect"]),
        num(r["file"], -1), num(r["line"])
    };
}

} // namespace

Json Instr::toJson() const
{
    Json o = Json::Object{};
    o.set("op", op);

    if (!args.empty())
    {
        o.set("a", strArray(args));
    }

    if (!flags.empty())
    {
        Json f = Json::Object{};

        for (const auto& [k, v] : flags)
        {
            f.set(k, strArray(v));
        }

        o.set("fl", f);
    }

    if (!data.isNull())
    {
        o.set("d", data);
    }

    if (target >= 0)
    {
        o.set("t", target);
    }

    o.set("l", line);

    if (file != 0)
    {
        o.set("f", file);
    }

    if (nofail)
    {
        o.set("nf", true);
    }

    return o;
}

std::optional<Instr> Instr::fromJson(const Json& o, std::string* err)
{
    Instr i;
    i.op = str(o["op"]);

    if (i.op.empty())
    {
        if (err)
        {
            *err = "instruction without op";
        }

        return std::nullopt;
    }

    i.args = strs(o["a"]);

    for (const auto& [k, v] : o["fl"].object())
    {
        i.flags[k] = strs(v);
    }

    i.data = o["d"];
    i.target = o.contains("t") ? num(o["t"], -1) : -1;
    i.line = num(o["l"]);
    i.file = num(o["f"]);
    i.nofail = o["nf"].asBool();
    return i;
}

Json Program::toJson() const
{
    Json pg = Json::Array{}, sec = Json::Array{}, fn = Json::Array{};

    for (const PageIR& p : pages)
    {
        pg.push(pageJson(p));
    }

    for (const SectionIR& s : sections)
    {
        sec.push(Json(Json::Object{})
                     .set("name", s.name)
                     .set("id", s.id)
                     .set("optional", s.optional)
                     .set("required", s.required)
                     .set("code", codeJson(s.code)));
    }

    for (const Function& f : functions)
    {
        fn.push(Json(Json::Object{}).set("name", f.name).set("code", codeJson(f.code)));
    }

    Json root = Json::Object{};
    root.set("format", requiredFormat())
        .set("target", target)
        .set("product", product)
        .set("name", name)
        .set("version", version)
        .set("exec_level", execLevel)
        .set("install_dir", installDir)
        .set("vars", strArray(vars))
        .set("sources", strArray(sources))
        .set("pages", pg)
        .set("sections", sec)
        .set("functions", fn);

    // the rest only when used, so programs without them stay byte-identical
    if (!wizardIcon.empty() || !wizardImage.empty() || !wizardColor.empty())
    {
        Json w = Json::Object{};

        if (!wizardIcon.empty())
        {
            w.set("icon", wizardIcon);
        }

        if (!wizardImage.empty())
        {
            w.set("image", wizardImage);
        }

        if (!wizardColor.empty())
        {
            w.set("color", wizardColor);
        }

        root.set("wizard", w);
    }

    if (!macBundleId.empty())
    {
        root.set("mac_bundle_id", macBundleId);
    }

    if (!requirements.empty())
    {
        Json req = Json::Array{};

        for (const RequirementIR& r : requirements)
        {
            req.push(requirementJson(r));
        }

        root.set("requires", req);
    }

    if (activation.enabled())
    {
        root.set("activation", activationJson(activation));
    }

    if (!langStrings.empty())
    {
        Json ls = Json::Object{};

        for (const auto& [n, per] : langStrings)
        {
            Json o = Json::Object{};

            for (const auto& [lang, text] : per)
            {
                o.set(lang, text);
            }

            ls.set(n, o);
        }

        root.set("lang_strings", ls);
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

std::optional<Program> Program::fromJson(const Json& o, std::string* err)
{
    if (const int f = num(o["format"]); f < 1 || f > kFormat)
    {
        if (err)
        {
            *err = "unsupported script format " + std::to_string(f);
        }

        return std::nullopt;
    }

    Program p;
    p.minFormat = num(o["format"]); // what it was written as: re-writing it must not lower the number
    p.target = str(o["target"]);
    p.product = str(o["product"]);
    p.name = str(o["name"]);
    p.version = str(o["version"]);
    p.execLevel = str(o["exec_level"]);
    p.installDir = str(o["install_dir"]);
    p.vars = strs(o["vars"]);
    p.sources = strs(o["sources"]);
    p.wizardIcon = str(o["wizard"]["icon"]);
    p.wizardImage = str(o["wizard"]["image"]);
    p.wizardColor = str(o["wizard"]["color"]);
    p.macBundleId = str(o["mac_bundle_id"]);
    p.activation = activationFrom(o["activation"]);

    for (const Json& r : o["requires"].array())
    {
        p.requirements.push_back(requirementFrom(r));
    }

    for (const auto& [n, per] : o["lang_strings"].object())
    {
        for (const auto& [lang, text] : per.object())
        {
            p.langStrings[n][lang] = text.asString();
        }
    }

    for (const Json& pg : o["pages"].array())
    {
        p.pages.push_back(pageFrom(pg));
    }

    const Json& fns = o["functions"];

    for (const Json& v : fns.array())
    {
        p.functions.push_back({ str(v["name"]), {} });
    }

    for (std::size_t i = 0; i < fns.size(); ++i)
    {
        if (!readCode(fns[i]["code"], &p.functions[i].code, int(fns.size()), int(p.sources.size()), err))
        {
            return std::nullopt;
        }
    }

    for (const Json& so : o["sections"].array())
    {
        SectionIR s
        {
            str(so["name"]),
            str(so["id"]),
            so["optional"].asBool(),
            so["required"].asBool(),
            {}
        };

        if (!readCode(so["code"], &s.code, int(fns.size()), int(p.sources.size()), err))
        {
            return std::nullopt;
        }

        p.sections.push_back(std::move(s));
    }

    return p;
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
    return family(platform) != platform.substr(0, platform.find('-'));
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

    std::string l = base::Text::replaceAll(base::Text::lowerUnicode(language), "_", "-");
    for (;;)
    {
        if (!l.empty())
        {
            if (const auto t = it->second.find(l); t != it->second.end())
            {
                return t->second;
            }
        }

        const std::size_t dash = l.rfind('-');

        if (dash == std::string::npos)
        {
            break;
        }

        l.resize(dash);
    }

    if (const auto en = it->second.find("en"); en != it->second.end())
    {
        return en->second;
    }

    return it->second.empty() ? std::string() : it->second.begin()->second;
}

std::string Program::expandLangText(const std::string& text, const std::string& language) const
{
    const auto r = Strings::interpolate(
        text,
        [&](const std::string& n) -> std::optional<std::string>
        {
            return langStrings.contains(n) ? langText(n, language) : "$" + n;
        },
        nullptr);
    return r.value_or(text);
}

} // namespace updraft::uds
