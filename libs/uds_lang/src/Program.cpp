#include <algorithm>
#include "updraft/uds/Program.h"
#include "updraft/base/Regex.h"
#include "updraft/base/Text.h"
#include "updraft/core/QtJson.h"
#include "updraft/uds/QtStrings.h"

namespace updraft::uds {

static QStringList q(const std::vector<std::string> &v);

QJsonObject Instr::toJson() const
{
    QJsonObject o{{"op", QString::fromStdString(op)}};
    if (!args.empty()) o["a"] = QJsonArray::fromStringList(q(args));
    if (!flags.empty()) {
        QJsonObject f;
        for (const auto &[k, v] : flags) f[QString::fromStdString(k)] = QJsonArray::fromStringList(q(v));
        o["fl"] = f;
    }
    if (!data.isNull()) o["d"] = QtJson::toQt(data);
    if (target >= 0) o["t"] = target;
    o["l"] = line;
    if (file != 0) o["f"] = file;
    if (nofail) o["nf"] = true;
    return o;
}

static QStringList strings(const QJsonValue &v)
{
    QStringList l;
    for (const QJsonValue &x : v.toArray()) l << x.toString();
    return l;
}

static QString q(const std::string &s) { return QString::fromStdString(s); }
static QStringList q(const std::vector<std::string> &v)
{
    QStringList l;
    for (const std::string &s : v) l << q(s);
    return l;
}
static std::string u8(const QJsonValue &v) { return v.toString().toStdString(); }
static std::vector<std::string> u8s(const QJsonValue &v)
{
    std::vector<std::string> l;
    for (const QJsonValue &x : v.toArray()) l.push_back(x.toString().toStdString());
    return l;
}

std::optional<Instr> Instr::fromJson(const QJsonObject &o, QString *err)
{
    Instr i;
    i.op = u8(o.value(u"op"));
    if (i.op.empty()) {
        if (err) *err = QStringLiteral("instruction without op");
        return std::nullopt;
    }
    i.args = u8s(o.value(u"a"));
    const QJsonObject f = o.value(u"fl").toObject();
    for (auto it = f.begin(); it != f.end(); ++it) i.flags[it.key().toStdString()] = u8s(it.value());
    i.data = QtJson::fromQt(o.value(u"d"));
    i.target = o.contains(u"t") ? o.value(u"t").toInt(-1) : -1;
    i.line = o.value(u"l").toInt();
    i.file = o.value(u"f").toInt();
    i.nofail = o.value(u"nf").toBool();
    return i;
}

static QJsonArray codeJson(const std::vector<Instr> &c)
{
    QJsonArray a;
    for (const Instr &i : c) a.append(i.toJson());
    return a;
}

QJsonObject Program::toJson() const
{
    QJsonArray pg;
    for (const auto &p : pages) {
        QJsonArray fl;
        for (const FieldIR &f : p.fields) {
            QJsonObject fo{{"kind", q(f.kind)}, {"var", q(f.var)}, {"label", q(f.label)}, {"def", q(f.def)}, {"pattern", q(f.pattern)},
                           {"options", QJsonArray::fromStringList(q(f.options))}, {"required", f.required}};
            if (!f.showIf.empty()) fo.insert(QStringLiteral("if"), q(f.showIf));   // only when used: older programs stay byte-identical
            fl.append(fo);
        }
        QJsonObject po{{"type", q(p.type)}, {"args", QJsonArray::fromStringList(q(p.args))}};
        if (p.type == "custom") { po.insert(QStringLiteral("id"), q(p.id)); po.insert(QStringLiteral("title"), q(p.title)); po.insert(QStringLiteral("fields"), fl); if (!p.validate.empty()) po.insert(QStringLiteral("validate"), q(p.validate)); }
        pg.append(po);
    }
    QJsonArray sec;
    for (const auto &s : sections)
        sec.append(QJsonObject{{"name", q(s.name)}, {"id", q(s.id)}, {"optional", s.optional}, {"required", s.required},
                               {"code", codeJson(s.code)}});
    QJsonArray fn;
    for (const auto &f : functions) fn.append(QJsonObject{{"name", q(f.name)}, {"code", codeJson(f.code)}});
    QJsonObject root{{"format", requiredFormat()},
                       {"target", target},
                       {"product", product},
                       {"name", name},
                       {"version", version},
                       {"exec_level", execLevel},
                       {"install_dir", installDir},
                       {"vars", QJsonArray::fromStringList(vars)},
                       {"sources", QJsonArray::fromStringList(sources)},
                       {"pages", pg},
                       {"sections", sec},
                       {"functions", fn}};
    if (!wizardIcon.isEmpty() || !wizardImage.isEmpty() || !wizardColor.isEmpty()) {   // only when used, as lang_strings
        QJsonObject w;
        if (!wizardIcon.isEmpty()) w.insert(QStringLiteral("icon"), wizardIcon);
        if (!wizardImage.isEmpty()) w.insert(QStringLiteral("image"), wizardImage);
        if (!wizardColor.isEmpty()) w.insert(QStringLiteral("color"), wizardColor);
        root.insert(QStringLiteral("wizard"), w);
    }
    if (!macBundleId.isEmpty()) root.insert(QStringLiteral("mac_bundle_id"), macBundleId);   // only when used
    if (!requirements.empty()) {   // only when used
        QJsonArray req;
        for (const RequirementIR &r : requirements) {
            QJsonObject o{{"kind", q(r.kind)}, {"args", QJsonArray::fromStringList(q(r.args))}, {"file", r.file}, {"line", r.line}};
            if (!r.dir.empty()) o.insert(QStringLiteral("dir"), q(r.dir));
            if (!r.installer.empty()) o.insert(QStringLiteral("installer"), q(r.installer));
            if (!r.installerArgs.empty()) o.insert(QStringLiteral("installer_args"), q(r.installerArgs));
            if (!r.detect.empty()) o.insert(QStringLiteral("detect"), q(r.detect));
            req.append(o);
        }
        root.insert(QStringLiteral("requires"), req);
    }
    if (activation.enabled()) {   // only when used
        root.insert(QStringLiteral("activation"),
                    QJsonObject{{"url", q(activation.url)}, {"page", q(activation.page)}, {"key", q(activation.keyVar)},
                                {"out", QJsonArray::fromStringList(q(activation.outVars))}, {"pubkey", q(activation.publicKey)},
                                {"timeout", activation.timeoutSec}, {"offline", activation.offlineAllowed}});
        if (!activation.deactivateUrl.empty()) {
            QJsonObject a = root.value(u"activation").toObject();
            a.insert(QStringLiteral("deactivate"), q(activation.deactivateUrl));
            root.insert(QStringLiteral("activation"), a);
        }
    }
    if (!langStrings.isEmpty()) {   // only when used: programs without LangString stay byte-identical
        QJsonObject ls;
        for (auto it = langStrings.cbegin(); it != langStrings.cend(); ++it) {
            QJsonObject per;
            for (auto l = it->cbegin(); l != it->cend(); ++l) per.insert(l.key(), l.value());
            ls.insert(it.key(), per);
        }
        root.insert(QStringLiteral("lang_strings"), ls);
    }
    return root;
}

static bool readCode(const QJsonArray &a, std::vector<Instr> *out, int fnCount, int nSources, QString *err)
{
    for (const QJsonValue &v : a) {
        auto i = Instr::fromJson(v.toObject(), err);
        if (!i) return false;
        const bool jump = i->op == "__jmp" || i->op == "__jf";
        if ((jump && (i->target < 0 || i->target > a.size()))
            || (i->op == "Call" && (i->target < 0 || i->target >= fnCount))
            || i->file < 0 || i->file >= std::max(1, nSources)) {
            if (err) *err = QStringLiteral("instruction target out of range (op %1)").arg(q(i->op));
            return false;
        }
        out->push_back(std::move(*i));
    }
    return true;
}

int Program::requiredFormat() const
{
    return std::max(minFormat, !requirements.empty() || activation.enabled() ? 2 : 1);
}

std::optional<Program> Program::fromJson(const QJsonObject &o, QString *err)
{
    if (const int f = o.value(u"format").toInt(); f < 1 || f > kFormat) {
        if (err) *err = QStringLiteral("unsupported script format %1").arg(o.value(u"format").toInt());
        return std::nullopt;
    }
    Program p;
    p.minFormat = o.value(u"format").toInt();   // what it was written as: re-writing it must not lower the number
    p.target = o.value(u"target").toString();
    p.product = o.value(u"product").toString();
    p.name = o.value(u"name").toString();
    p.version = o.value(u"version").toString();
    p.execLevel = o.value(u"exec_level").toString();
    p.installDir = o.value(u"install_dir").toString();
    p.vars = strings(o.value(u"vars"));
    p.sources = strings(o.value(u"sources"));
    {
        const QJsonObject w = o.value(u"wizard").toObject();
        p.wizardIcon = w.value(u"icon").toString();
        p.wizardImage = w.value(u"image").toString();
        p.wizardColor = w.value(u"color").toString();
    }
    p.macBundleId = o.value(u"mac_bundle_id").toString();
    {
        const QJsonObject a = o.value(u"activation").toObject();
        p.activation.url = u8(a.value(u"url"));
        p.activation.page = u8(a.value(u"page"));
        p.activation.keyVar = u8(a.value(u"key"));
        p.activation.outVars = u8s(a.value(u"out"));
        p.activation.publicKey = u8(a.value(u"pubkey"));
        p.activation.timeoutSec = a.value(u"timeout").toInt(20);
        p.activation.offlineAllowed = a.value(u"offline").toBool();
        p.activation.deactivateUrl = u8(a.value(u"deactivate"));
    }
    for (const QJsonValue &v : o.value(u"requires").toArray()) {
        const QJsonObject r = v.toObject();
        RequirementIR req;
        req.kind = u8(r.value(u"kind"));
        req.args = u8s(r.value(u"args"));
        req.dir = u8(r.value(u"dir"));
        req.installer = u8(r.value(u"installer"));
        req.installerArgs = u8(r.value(u"installer_args"));
        req.detect = u8(r.value(u"detect"));
        req.file = r.value(u"file").toInt(-1);
        req.line = r.value(u"line").toInt();
        p.requirements.push_back(req);
    }
    {
        const QJsonObject ls = o.value(u"lang_strings").toObject();
        for (auto it = ls.begin(); it != ls.end(); ++it) {
            QMap<QString, QString> per;
            const QJsonObject po = it->toObject();
            for (auto l = po.begin(); l != po.end(); ++l) per.insert(l.key(), l.value().toString());
            p.langStrings.insert(it.key(), per);
        }
    }
    for (const QJsonValue &v : o.value(u"pages").toArray()) {
        const QJsonObject po = v.toObject();
        PageIR pg;
        pg.type = u8(po.value(u"type"));
        pg.args = u8s(po.value(u"args"));
        pg.id = u8(po.value(u"id"));
        pg.title = u8(po.value(u"title"));
        pg.validate = u8(po.value(u"validate"));
        for (const QJsonValue &fv : po.value(u"fields").toArray()) {
            const QJsonObject fo = fv.toObject();
            FieldIR f;
            f.kind = u8(fo.value(u"kind"));
            f.var = u8(fo.value(u"var"));
            f.label = u8(fo.value(u"label"));
            f.def = u8(fo.value(u"def"));
            f.pattern = u8(fo.value(u"pattern"));
            f.options = u8s(fo.value(u"options"));
            f.required = fo.value(u"required").toBool();
            f.showIf = u8(fo.value(u"if"));
            pg.fields.push_back(f);
        }
        p.pages.push_back(pg);
    }
    const QJsonArray fns = o.value(u"functions").toArray();
    for (const QJsonValue &v : fns) p.functions.push_back({u8(v.toObject().value(u"name")), {}});
    int idx = 0;
    for (const QJsonValue &v : fns) {
        if (!readCode(v.toObject().value(u"code").toArray(), &p.functions[idx++].code, int(fns.size()), int(p.sources.size()), err))
            return std::nullopt;
    }
    for (const QJsonValue &v : o.value(u"sections").toArray()) {
        const QJsonObject so = v.toObject();
        SectionIR s{u8(so.value(u"name")), u8(so.value(u"id")), so.value(u"optional").toBool(),
                    so.value(u"required").toBool(), {}};
        if (!readCode(so.value(u"code").toArray(), &s.code, int(fns.size()), int(p.sources.size()), err))
            return std::nullopt;
        p.sections.push_back(std::move(s));
    }
    return p;
}

int Program::functionIndex(const QString &n) const
{
    for (int i = 0; i < int(functions.size()); ++i)
        if (QString::fromStdString(functions[i].name).compare(n, Qt::CaseInsensitive) == 0) return i;
    return -1;
}

int Program::instructionCount() const
{
    int n = 0;
    for (const auto &s : sections) n += int(s.code.size());
    for (const auto &f : functions) n += int(f.code.size());
    return n;
}

bool validateField(const FieldIR &f, const std::string &value, std::string *normalized, std::string *why)
{
    using base::Text;
    auto fail = [&](const std::string &m) { if (why) *why = m; return false; };
    if (f.kind == "check") {
        // only ASCII words are accepted, so ASCII lower-casing decides the same as Unicode would
        const std::string l = Text::lower(Text::trimmedUnicode(value));
        const bool on = l == "1" || l == "true" || l == "yes" || l == "on";
        const bool off = l.empty() || l == "0" || l == "false" || l == "no" || l == "off";
        if (!on && !off) return fail("'" + value + "' is not a yes/no value");
        if (f.required && !on) return fail("must be ticked");
        if (normalized) *normalized = on ? "1" : "0";
        return true;
    }
    // No field takes a line break or other control character (the wizard cannot type one; the command line can), and
    // answers end up in files and command lines.
    for (const char c : value)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) return fail("contains a control character");
    if (f.required && Text::trimmedUnicode(value).empty()) return fail("is required");
    const bool listed = std::find(f.options.begin(), f.options.end(), value) != f.options.end();
    if ((f.kind == "combo" || f.kind == "radio") && !(value.empty() && !f.required) && !listed)
        return fail("'" + value + "' is not one of: " + Text::join(f.options, ", "));
    if (!f.pattern.empty() && !value.empty()) {
        // \A...\z: with a plain ^...$ wrapper (or an author's own $), "80\n" would match "[0-9]+"
        const auto re = base::Regex::compile(f.pattern);
        if (!re || !re->matchesWhole(value)) return fail("'" + value + "' does not match " + f.pattern);
    }
    if (normalized) *normalized = value;
    return true;
}

} // namespace updraft::uds

namespace updraft::uds {

QString Program::langText(const QString &name, const QString &language) const
{
    const auto it = langStrings.constFind(name.toUpper());
    if (it == langStrings.cend()) return {};
    QString l = language.toLower().replace(u'_', u'-');
    for (;;) {
        if (!l.isEmpty() && it->contains(l)) return it->value(l);
        const int dash = l.lastIndexOf(u'-');
        if (dash < 0) break;
        l.truncate(dash);
    }
    if (it->contains(QStringLiteral("en"))) return it->value(QStringLiteral("en"));
    return it->isEmpty() ? QString() : it->cbegin().value();
}

QString Program::expandLangText(const QString &text, const QString &language) const
{
    const auto r = interpolate(text, [&](const QString &n) -> std::optional<QString> {
        return langStrings.contains(n) ? langText(n, language) : QStringLiteral("$") + n;
    }, nullptr);
    return r.value_or(text);
}

} // namespace updraft::uds
