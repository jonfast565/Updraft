#include "updraft/legacy/View.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <map>

namespace updraft::legacy
{

using base::Text;

namespace
{

constexpr std::size_t kNotes = 600;        // enough to read before installing
constexpr std::string_view kBreak = "\\n"; // a line break inside an ini value

class Ini
{
public:
    void section(const std::string& name) { m_out += "[" + name + "]\r\n"; }

    void value(const char* key, const std::string& v) { m_out += std::string(key) + "=" + v + "\r\n"; }

    void value(const char* key, bool v) { value(key, std::string(v ? "1" : "0")); }

    void badge(const char* key, const View::Badge& b)
    {
        value(key, std::to_string(int(b.tone)) + b.text);
    } // "2Up to date"

    std::string take() { return std::move(m_out); }

private:
    std::string m_out;
};

// Its own reader: Windows' GetPrivateProfileString reads the whole file again for every value.
class IniReader
{
public:
    explicit IniReader(std::string_view text)
    {
        std::map<std::string, std::string>* section = nullptr;
        for (std::string line : Text::split(text, '\n'))
        {
            if (!line.empty() && line.back() == '\r')
            {
                line.pop_back();
            }

            const std::size_t equals = line.find('=');
            if (line.size() > 2 && line[0] == '[' && line.back() == ']')
            {
                section = &m_sections[line.substr(1, line.size() - 2)];
            }
            else if (section && equals != std::string::npos)
            {
                (*section)[line.substr(0, equals)] = line.substr(equals + 1);
            }
        }
    }

    std::string text(const std::string& section, const char* key) const
    {
        const auto s = m_sections.find(section);

        if (s == m_sections.end())
        {
            return {};
        }

        const auto v = s->second.find(key);
        return v == s->second.end() ? std::string() : v->second;
    }

    bool flag(const std::string& section, const char* key) const { return text(section, key) == "1"; }

    int number(const std::string& section, const char* key) const
    {
        std::int64_t n = 0;
        return Text::toInt64(text(section, key), &n) && n >= 0 && n < 100 ? int(n) : 0;
    }

    View::Badge badge(const std::string& section, const char* key) const
    {
        const std::string v = text(section, key);

        if (v.empty() || v[0] < '0' || v[0] > '4')
        {
            return {};
        }

        return { View::Tone(v[0] - '0'), v.substr(1) };
    }

    bool has(const std::string& section) const { return m_sections.count(section) > 0; }

private:
    std::map<std::string, std::map<std::string, std::string>> m_sections;
};

} // namespace

View::Tone View::toneOf(ProductStatus::Kind kind)
{
    using K = ProductStatus::Kind;

    switch (kind)
    {
    case K::Ready:
        return Tone::Accent;
    case K::Current:
        return Tone::Success;
    case K::Waiting:
    case K::Restart:
    case K::Blocked:
        return Tone::Warning;
    case K::Failed:
        return Tone::Danger;
    case K::Skipped:
    case K::Unknown:
        break;
    }

    return Tone::Neutral;
}

std::string View::oneLine(std::string_view s)
{
    std::string out(s);

    for (char& c : out)
    {
        if (static_cast<unsigned char>(c) < 0x20)
        {
            c = ' ';
        }
    }

    return out;
}

// Headings, list marks, bold, code and links; anything else stays as it was written.
std::string View::plain(std::string_view markdown)
{
    std::string out;

    for (std::string line : Text::split(std::string(markdown.substr(0, kNotes)), '\n'))
    {
        line = oneLine(line);

        const std::size_t text = line.find_first_not_of("# ");
        if (!line.empty() && line[0] == '#')
        {
            line = text == std::string::npos ? "" : line.substr(text);
        }

        if (line.rfind("- ", 0) == 0 || line.rfind("* ", 0) == 0)
        {
            line = "\u2022 " + line.substr(2);
        }

        line = Text::replaceAll(Text::replaceAll(line, "**", ""), "`", "");

        for (std::size_t open; (open = line.find("](")) != std::string::npos;)
        {
            const std::size_t start = line.rfind('[', open), end = line.find(')', open);

            if (start == std::string::npos || end == std::string::npos)
            {
                break;
            }

            line = line.substr(0, start) + line.substr(start + 1, open - start - 1) + line.substr(end + 1);
        }

        if (!line.empty() || !out.empty())
        {
            out += line + "\n";
        }
    }

    while (!out.empty() && (out.back() == '\n' || out.back() == ' '))
    {
        out.pop_back();
    }

    return out;
}

std::string View::sentence(const std::string& s)
{
    return s.empty() || std::string_view(".!?").find(s.back()) != std::string_view::npos ? s : s + ".";
}

View::Software View::about(const ProductStatus& s)
{
    using K = ProductStatus::Kind;
    const std::string what = s.name + (s.available.empty() ? "" : " " + s.available);
    const auto titled = [&](const std::string& title, const std::string& text)
    {
        return Software
        {
            s.name,
            s.installed,
            s.available,
            s.channel,
            { toneOf(s.kind), s.state },
            title,
            text,
            plain(s.notes),
            s.canInstall,
            s.canLater,
            s.canWindow,
            s.canReinstall,
            s.skipped,
            s.previous
        };
    };

    const std::string advice = s.advice.empty() ? std::string() : " " + s.advice;
    switch (s.kind)
    {
    case K::Ready:
        return titled(what + " is ready to install",
                      (s.installed.empty() ? "Not installed yet." : "Replaces " + s.installed + ".") +
                          (s.message == "Ready to install" ? "" : " " + sentence(s.message)));
    case K::Skipped:
        return titled(what + " is skipped", sentence(s.message));
    case K::Current:
        return titled(s.name + " is up to date", "Version " + s.installed + " is installed.");
    case K::Restart:
        return titled("Restart to finish " + s.name, s.advice);
    case K::Blocked:
        return titled(what + " cannot be installed", sentence(s.message) + advice);
    case K::Failed:
        return titled(what + (s.state == "Failed" ? " failed" : " was interrupted"), sentence(s.message) + advice);
    case K::Waiting:
        return titled(what + (s.state == "Opened" ? " was opened" : " is waiting"), sentence(s.message));
    case K::Unknown:
        break;
    }

    return titled(s.name, sentence(s.message));
}

std::string View::whyNot(const SoftwareStatus& s)
{
    if (s.install == "approval" && s.denied)
    {
        return "An administrator denied it. You can ask again.";
    }

    if (s.install == "approval")
    {
        return s.request == "asked" ? "Requested. An administrator decides."
               : s.request.empty() ? "An administrator decides."
                                   : "It needs an administrator's approval, and asking is turned off on this computer.";
    }

    if (!s.install.empty() && s.install != "installed")
    {
        return SoftwareOffer::text(s.install);
    }

    return s.installed.empty() || s.remove.empty() ? std::string() : SoftwareOffer::text(s.remove);
}

View::Package View::package(const SoftwareStatus& s)
{
    using S = SoftwareOffer::Standing;

    static const std::map<S, Badge> kStates =
    {
        {
            S::UpdateReady,
            { Tone::Accent, "Update ready" }
        },
        {
            S::Waiting,
            { Tone::Accent, "Installs later" }
        },
        {
            S::Installed,
            { Tone::Success, "Installed" }
        },
        {
            S::Withdrawn,
            { Tone::Warning, "No longer offered" }
        },
        {
            S::Asked,
            { Tone::Neutral, "Asked for" }
        },
        {
            S::Available,
            { Tone::Neutral, "Available" }
        },
        {
            S::NeedsApproval,
            { Tone::Neutral, "Needs approval" }
        },
        {
            S::Unavailable,
            { Tone::Neutral, "Not available" }
        }
    };

    const S standing = SoftwareOffer::standing(s.state, s.install, s.request);

    Package p
    {
        s.id,
        s.name,
        s.state == "update" || s.installed.empty() ? s.version : s.installed,
        s.category,
        s.publisher,
        s.summary,
        Text::join(s.tags, " "),
        s.top,
        s.icon,
        kStates.at(standing),
        int(standing),
        {},
        {},
        false,
        false,
        !s.installed.empty()
    };

    p.text = s.publisher + (s.publisher.empty() || p.version.empty() ? "" : ", ") +
             (p.version.empty() ? "" : (s.publisher.empty() ? "Version " : "version ") + p.version);

    if (s.state == "update")
    {
        p.text += (p.text.empty() ? "" : ", ") + s.installed + " is installed";
    }

    p.text = sentence(p.text);

    if (standing == S::Installed)
    {
        p.text = "Installed. " + p.text; // its icon has only a mark
    }

    if (const std::string why = whyNot(s); !why.empty())
    {
        p.text += (p.text.empty() ? "" : " ") + why;
    }

    const bool nothing = s.install == "installed" || s.install == "managed" || s.state == "withdrawn";
    p.first = nothing ? "" : s.install == "approval" ? "Ask..." : s.state == "update" ? "Update" : "Install";
    p.can = s.install.empty() || (s.install == "approval" && s.request.empty());
    p.canRemove = !s.installed.empty() && s.remove.empty();
    return p;
}

View::Event View::event(const State::Past& h)
{
    using R = Attempt::Result;
    const Attempt& a = h.attempt;
    const Badge result = a.result == R::Installed ? Badge{ Tone::Success, "Succeeded" }
                         : a.result == R::Failed  ? Badge{ Tone::Danger, "Failed" }
                         : a.result == R::Removed ? Badge{ Tone::Success, "Removed" }
                                                  : Badge{ Tone::Warning, "Opened" };
    return { Engine::when(a.at), h.product, a.version.toString(), result, a.message };
}

View View::of(const Engine* engine, const std::string& error, const std::string& checked, Charset::Name charset)
{
    View v;
    const auto shown = [charset](const std::string& s)
    {
        return Charset::display(s, charset);
    };

    v.error = shown(oneLine(error));
    const std::vector<ProductStatus> all = engine ? engine->status() : std::vector<ProductStatus>();
    v.subtitle = (engine ? engine->platform() + ", " : std::string()) + "last checked " +
                 (checked.empty() ? "never" : checked.substr(checked.find(' ') + 1));
    v.status = { Tone::Success, Engine::headline(all) };

    for (const ProductStatus& s : all)
    {
        v.software.push_back(about(s));
        v.software.back().text = shown(v.software.back().text);
        v.software.back().notes = shown(v.software.back().notes);
        v.canUpdate = v.canUpdate || (s.canInstall && !s.attended && !s.skipped);

        const Tone tone = toneOf(s.kind);
        if (tone != Tone::Neutral && s.kind != ProductStatus::Kind::Current)
        {
            v.status.tone = std::max(v.status.tone == Tone::Success ? Tone::Accent : v.status.tone, tone);
        }
    }

    v.paused = engine && engine->paused();

    if (v.paused)
    {
        v.status = { std::max(v.status.tone, Tone::Warning), "Paused. " + v.status.text };
    }

    if (checked.empty())
    {
        v.status = error.empty() ? Badge{ Tone::Neutral, "Not checked yet" } : Badge{ Tone::Danger, "Check failed" };
    }

    if (engine && engine->nothingYet() && !v.paused)
    {
        v.status = { Tone::Neutral, "Nothing published yet" };
    }

    if (!engine)
    {
        return v;
    }

    for (const SoftwareStatus& s : engine->software())
    {
        v.packages.push_back(package(s));

        for (std::string* text :
        {
            &v.packages.back().name, &v.packages.back().category, &v.packages.back().publisher,
            &v.packages.back().summary, &v.packages.back().text
        })
        {
            *text = shown(oneLine(*text));
        }
    }

    for (const State::Past& h : engine->history())
    {
        v.history.insert(v.history.begin(), event(h));
    }

    for (Event& e : v.history)
    {
        e.note = shown(e.note);
    }

    v.about(*engine);

    for (std::string* text : { &v.health.text, &v.healthText })
    {
        *text = shown(*text);
    }

    v.facts = engine->facts();

    for (auto& [name, value] : v.facts)
    {
        value = shown(value);
    }

    return v;
}

void View::about(const Engine& engine)
{
    const auto all = engine.attention();
    programs = engine.showsPrograms();
    help = engine.asksForHelp();
    services = engine.services();

    if (all.empty())
    {
        healthText = engine.advisedAt() ? "Nothing from your fleet, as of " + Engine::when(*engine.advisedAt()) + "."
                                        : std::string();
        return;
    }

    health = { Tone::Warning, all.size() == 1 ? all[0].title : std::to_string(all.size()) + " things need attention" };
    healthText = all.size() == 1 ? all[0].text : all[0].title + ", " + all[1].title + (all.size() > 2 ? ", ..." : "");
}

std::string View::ini() const // View::fromIni reads it
{
    Ini out;
    out.section("Updraft");
    out.value("Subtitle", subtitle);
    out.badge("Status", status);
    out.value("Error", error);
    out.value("CanUpdate", canUpdate);
    out.value("Paused", paused);
    out.badge("Health", health);
    out.value("HealthText", oneLine(healthText));
    out.value("Programs", programs);
    out.value("Help", help);
    int n = 0;

    for (const Software& s : software)
    {
        out.section("Software" + std::to_string(++n));
        out.value("Name", s.name);
        out.value("Installed", s.installed);
        out.value("Target", s.target);
        out.value("Channel", s.channel);
        out.badge("State", s.state);
        out.value("Title", s.title);
        out.value("Text", oneLine(s.text));
        out.value("Notes", Text::replaceAll(s.notes, "\n", std::string(kBreak)));
        out.value("CanInstall", s.canInstall);
        out.value("CanLater", s.canLater);
        out.value("CanWindow", s.canWindow);
        out.value("CanReinstall", s.canReinstall);
        out.value("Skipped", s.skipped);
        out.value("Previous", s.previous);
    }

    n = 0;

    for (const Package& p : packages)
    {
        out.section("Package" + std::to_string(++n));
        out.value("Id", p.id);
        out.value("Name", p.name);
        out.value("Version", p.version);
        out.value("Category", p.category);
        out.value("Publisher", p.publisher);
        out.value("Summary", p.summary);
        out.value("Tags", p.tags);
        out.value("Top", p.top);
        out.value("Icon", p.icon);
        out.badge("State", p.state);
        out.value("Rank", std::to_string(p.rank));
        out.value("Text", p.text);
        out.value("First", p.first);
        out.value("Can", p.can);
        out.value("CanRemove", p.canRemove);
        out.value("IsInstalled", p.isInstalled);
    }

    n = 0;

    for (const Event& e : history)
    {
        out.section("History" + std::to_string(++n));
        out.value("When", e.when);
        out.value("Product", e.product);
        out.value("Version", e.version);
        out.badge("Result", e.result);
        out.value("Note", oneLine(e.note));
    }

    n = 0;

    for (const auto& [name, value] : facts)
    {
        out.section("Fact" + std::to_string(++n));
        out.value("Name", name);
        out.value("Value", oneLine(value));
    }

    n = 0;

    for (const std::string& name : services)
    {
        out.section("Service" + std::to_string(++n));
        out.value("Name", name);
    }

    return out.take();
}

View View::fromIni(std::string_view text)
{
    const IniReader in(text);
    View v;
    v.subtitle = in.text("Updraft", "Subtitle");
    v.status = in.badge("Updraft", "Status");
    v.error = in.text("Updraft", "Error");
    v.canUpdate = in.flag("Updraft", "CanUpdate");
    v.paused = in.flag("Updraft", "Paused");
    v.health = in.badge("Updraft", "Health");
    v.healthText = in.text("Updraft", "HealthText");
    v.programs = in.flag("Updraft", "Programs");
    v.help = in.flag("Updraft", "Help");
    const auto section = [&in](const char* kind, std::size_t n)
    {
        const std::string s = kind + std::to_string(n + 1);
        return in.has(s) ? s : std::string();
    };

    for (std::string s; !(s = section("Software", v.software.size())).empty();)
    {
        v.software.push_back(
        {
            in.text(s, "Name"), in.text(s, "Installed"), in.text(s, "Target"), in.text(s, "Channel"),
            in.badge(s, "State"), in.text(s, "Title"), in.text(s, "Text"),
            Text::replaceAll(in.text(s, "Notes"), kBreak, "\n"), in.flag(s, "CanInstall"), in.flag(s, "CanLater"),
            in.flag(s, "CanWindow"), in.flag(s, "CanReinstall"), in.flag(s, "Skipped"), in.text(s, "Previous")
        });
    }

    for (std::string s; !(s = section("Package", v.packages.size())).empty();)
    {
        v.packages.push_back(
        {
            in.text(s, "Id"), in.text(s, "Name"), in.text(s, "Version"), in.text(s, "Category"),
            in.text(s, "Publisher"), in.text(s, "Summary"), in.text(s, "Tags"), in.text(s, "Top"), in.text(s, "Icon"),
            in.badge(s, "State"), in.number(s, "Rank"), in.text(s, "Text"), in.text(s, "First"), in.flag(s, "Can"),
            in.flag(s, "CanRemove"), in.flag(s, "IsInstalled")
        });
    }

    for (std::string s; !(s = section("History", v.history.size())).empty();)
    {
        v.history.push_back(
        {
            in.text(s, "When"), in.text(s, "Product"), in.text(s, "Version"), in.badge(s, "Result"), in.text(s, "Note")
        });
    }

    for (std::string s; !(s = section("Fact", v.facts.size())).empty();)
    {
        v.facts.push_back({ in.text(s, "Name"), in.text(s, "Value") });
    }

    for (std::string s; !(s = section("Service", v.services.size())).empty();)
    {
        v.services.push_back(in.text(s, "Name"));
    }

    return v;
}

} // namespace updraft::legacy
