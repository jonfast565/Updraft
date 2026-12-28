#include "updraft/results/ResultFile.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/results/Group.h"
#include "updraft/results/Groups.h"
#include "updraft/results/PlainText.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <numeric>
#include <set>

namespace updraft::results
{

using base::Json;
using base::Text;
using Format = ResultFile::Format;

// Writes one report to one sink.
class ResultFile::Writer
{
public:
    Writer(const Report& r, const TextStore& texts, const Options& o, const Sink& sink)
        : m_r(r),
          m_texts(texts),
          m_o(o),
          m_sink(sink),
          m_which(o.which)
    {
        if (m_which.empty())
        {
            m_which.resize(r.rows.size());
            std::iota(m_which.begin(), m_which.end(), std::size_t(0));
        }
    }

    bool run()
    {
        if (m_o.format == Format::Text)
        {
            text();
        }
        else if (m_o.format == Format::Csv)
        {
            csv();
        }
        else
        {
            json();
        }

        return m_ok;
    }

private:
    void put(std::string_view s) { m_ok = m_ok && m_sink(s); }

    // A machine's text without anything a terminal would act on. Whole lines are cleaned at a time, so a sequence cut
    // by the edge of a piece is still seen; a very long line goes out in parts.
    void body(const std::string& key, bool csvQuotes = false)
    {
        std::string held;
        char last = '\n';

        const auto send = [&](std::string_view s)
        {
            std::string currentText = m_o.raw ? std::string(s) : PlainText::clean(s);

            if (!currentText.empty())
            {
                last = currentText.back();
            }

            put(csvQuotes ? Text::replaceAll(currentText, "\"", "\"\"") : currentText);
        };

        const auto out = [&](std::string_view p)
        {
            held.append(p);

            const std::size_t end = held.rfind('\n');

            if (end == std::string::npos && held.size() < 1024 * 1024)
            {
                return m_ok;
            }

            const std::size_t n = end == std::string::npos ? held.size() : end + 1;

            send(std::string_view(held).substr(0, n));
            held.erase(0, n);
            return m_ok;
        };

        m_texts.read(key, out);
        send(held);

        if (!csvQuotes && last != '\n')
        {
            put("\n");
        }
    }

    void output(const Row& row)
    {
        if (const std::string note = row.textNote(); !note.empty())
        {
            put("[" + note + "]\n");
        }

        if (!row.hasText())
        {
            return;
        }

        if (!row.out.empty())
        {
            body(row.out);
        }

        if (row.err.empty())
        {
            return;
        }

        put("--- stderr ---\n");
        body(row.err);
    }

    std::string safe(const std::string& s) const { return m_o.raw ? s : PlainText::clean(s); }

    void text()
    {
        put(safe(ResultFile::summaryText(m_r)));

        if (m_o.grouped)
        {
            groups();
        }
        else
        {
            for (const std::size_t i : m_which)
            {
                const Row& row = m_r.rows[i];

                put("\n== " + safe(row.name) + " (" + row.machine.substr(0, 12) + ") == " + safe(row.stateText()) +
                    "\n");
                output(row);
            }
        }
    }

    void groups()
    {
        if (const std::string currentText = m_o.ignore.text(); !currentText.empty())
        {
            put(safe(currentText) + "\n");
        }

        const bool byOutput = Groups::outputFirst(m_r);
        for (const Group& g :
             byOutput ? Groups::byOutput(m_r, m_which, m_texts, m_o.ignore) : Groups::byOutcome(m_r, m_which))
        {
            std::vector<std::string> names;

            for (const std::size_t i : g.rows)
            {
                names.push_back(m_r.rows[i].name);
            }

            put("\n== " + safe(g.label) + " ==\n" + safe(Text::join(names, ", ")) + "\n");

            if (byOutput && g.hasText)
            {
                output(m_r.rows[g.rows[0]]);
            }
        }
    }

    // One row per machine. Output goes into the last two fields, whole.
    void csv()
    {
        put("machine,name,command,ring,outcome,finished,reason,exit_code,seconds,failed_checks,version,output_state,stdout,stderr\r\n");

        for (const std::size_t i : m_which)
        {
            const Row& row = m_r.rows[i];

            const auto number = [](const auto& n)
            {
                return n ? std::to_string(*n) : std::string();
            };

            const std::vector<std::string> fields
            {
                row.machine, row.name, row.command, row.ring < 0 ? "" : std::to_string(row.ring + 1),
                Row::stateName(row.state), row.settled ? "yes" : "no", row.reason, number(row.exitCode),
                number(row.seconds), Text::join(row.failedChecks, ", "), row.version, Row::textName(row.text)
            };

            std::string line;

            for (const std::string& f : fields)
            {
                line += csvField(safe(f)) + ",";
            }

            put(line);
            csvText(row.hasText() ? row.out : std::string());
            put(",");
            csvText(row.hasText() ? row.err : std::string());
            put("\r\n");
        }
    }

    void csvText(const std::string& key)
    {
        if (key.empty())
        {
            return;
        }

        const std::string first = m_texts.text(key, 256);

        put(csvField(m_o.raw ? first : PlainText::clean(first)).substr(0, 2) == "\"'" ? "\"'" : "\"");
        body(key, true);
        put("\"");
    }

    Json pushes() const
    {
        Json list = Json::Array{};

        for (const Push& push : m_r.pushes)
        {
            list.push(Json()
                          .set("id", push.id)
                          .set("action", push.action)
                          .set("subject", push.subject)
                          .set("version", push.version)
                          .set("sent", push.sent)
                          .set("expires", push.expires)
                          .set("expired", push.expired)
                          .set("known", push.known));
        }

        return list;
    }

    Json rings() const
    {
        Json list = Json::Array{};

        for (const RingCount& ring : m_r.rings)
        {
            list.push(Json()
                          .set("name", ring.name)
                          .set("healthy", ring.healthy)
                          .set("failed", ring.failed)
                          .set("refused", ring.refused)
                          .set("waiting", ring.waitingKnown ? Json(ring.waiting) : Json())
                          .set("waiting_estimate", ring.waitingEstimate));
        }

        return list;
    }

    static Json summaryOf(const Summary& summary)
    {
        Json outcomes = Json::Object{};
        Json exits = Json::Object{};

        for (const auto& [state, count] : summary.states)
        {
            outcomes.set(Row::stateName(state), count);
        }

        for (const auto& [code, count] : summary.exitCodes)
        {
            exits.set(std::to_string(code), count);
        }

        Json out;

        out.set("machines", summary.machines)
            .set("finished", summary.finished)
            .set("outcomes", std::move(outcomes))
            .set("exit_codes", std::move(exits));

        if (summary.typicalSeconds)
        {
            out.set("typical_seconds", *summary.typicalSeconds)
                .set("slowest_seconds", *summary.slowestSeconds)
                .set("slowest", summary.slowest);
        }

        return out;
    }

    // {"format": "updraft-results", "version": 1, ...}: documented in docs/fleet-console.md. Each text is there once.
    void json()
    {
        const Summary summary = m_r.summary();

        put("{\"format\":\"updraft-results\",\"version\":" + std::to_string(kJsonVersion) + ",\"generated\":" +
            Json(m_o.generated.empty() ? base::Time::toIso(base::Time::now()) : m_o.generated).dump() +
            ",\"title\":" + quoted(m_r.title) + ",\"complete\":" + (summary.complete() ? "true" : "false") +
            ",\"commands\":" + escaped(pushes().dump()) + ",\"rings\":" + escaped(rings().dump()) +
            ",\"summary\":" + escaped(summaryOf(summary).dump()) + ",\"machines\":[");

        std::set<std::string> texts;

        for (std::size_t n = 0; n < m_which.size(); ++n)
        {
            put((n ? ",\n" : "\n") + escaped(machine(m_r.rows[m_which[n]], &texts).dump()));
        }

        put("],\"texts\":{");

        bool first = true;
        for (const std::string& key : texts)
        {
            put((first ? "\n" : ",\n") + Json(key).dump() + ":" +
                quoted(m_texts.text(key, std::size_t(m_texts.size(key)))));
            first = false;
        }

        put("}}\n");
    }

    static Json machine(const Row& r, std::set<std::string>* texts)
    {
        const auto text = [&](const std::string& key)
        {
            if (key.empty())
            {
                return Json();
            }

            texts->insert(key);
            return Json(key);
        };

        Json checks = Json::Array{};
        Json currentJson;

        for (const std::string& c : r.failedChecks)
        {
            checks.push(c);
        }

        currentJson.set("machine", r.machine)
            .set("name", r.name)
            .set("command", r.command)
            .set("ring", r.ring < 0 ? Json() : Json(r.ring + 1));
        currentJson.set("outcome", Row::stateName(r.state))
            .set("finished", r.settled)
            .set("code", r.code)
            .set("reason", r.reason);
        currentJson.set("exit_code", r.exitCode ? Json(*r.exitCode) : Json())
            .set("timed_out", r.timedOut)
            .set("seconds", r.seconds ? Json(*r.seconds) : Json());
        currentJson.set("failed_checks", std::move(checks))
            .set("version", r.version)
            .set("output", Row::textName(r.text));
        currentJson.set("stdout", r.hasText() ? text(r.out) : Json()).set("stderr", r.hasText() ? text(r.err) : Json());
        return currentJson;
    }

    // JSON escapes the C0 controls itself; the C1 ones and DEL would otherwise reach a terminal as they are.
    static std::string escaped(std::string s)
    {
        std::string out;

        out.reserve(s.size());

        for (std::size_t i = 0; i < s.size(); ++i)
        {
            const auto c = static_cast<unsigned char>(s[i]),
                       n = static_cast<unsigned char>(i + 1 < s.size() ? s[i + 1] : 0);
            const bool c1 = c == 0xC2 && n >= 0x80 && n < 0xA0;

            if (!c1 && c != 0x7F)
            {
                out += s[i];
                continue;
            }

            char code[8];

            std::snprintf(code, sizeof code, "\\u%04x", unsigned(c1 ? n : c));
            out += code;
            i += c1;
        }

        return out;
    }

    static std::string quoted(const std::string& s) { return escaped(Json(s).dump()); }

    const Report& m_r;
    const TextStore& m_texts;
    const Options& m_o;
    const Sink& m_sink;
    std::vector<std::size_t> m_which;
    bool m_ok = true;
};

std::optional<Format> ResultFile::formatFromName(std::string_view name)
{
    if (name == "text")
    {
        return Format::Text;
    }

    if (name == "csv")
    {
        return Format::Csv;
    }

    if (name == "json")
    {
        return Format::Json;
    }

    return std::nullopt;
}

bool ResultFile::write(const Report& r, const TextStore& texts, const Options& o, const Sink& sink)
{
    return Writer(r, texts, o, sink).run();
}

bool ResultFile::save(const std::string& path, const Report& r, const TextStore& texts, const Options& o,
                      std::string* why)
{
    const std::string part = path + ".part";

    if (!base::Fs::writeFileAtomic(part, "", base::Fs::Access::Private, why))
    {
        return false; // owner-only before anything is in it
    }

    std::ofstream out(base::Fs::path(part), std::ios::binary | std::ios::app);

    const auto sink = [&out](std::string_view s)
    {
        return bool(out.write(s.data(), std::streamsize(s.size())));
    };

    const bool written = write(r, texts, o, sink);

    out.close();

    std::error_code ec;

    if (written && out)
    {
        std::filesystem::rename(base::Fs::path(part), base::Fs::path(path), ec);
    }

    if (written && out && !ec)
    {
        return true;
    }

    base::Fs::remove(part);

    *why = ec ? ec.message() : "the file could not be written";

    return false;
}

std::string ResultFile::csvField(std::string_view s)
{
    // =, +, -, @, a tab or a line end first starts a formula in some spreadsheet, also after spaces
    const std::size_t at = s.find_first_not_of(' ');
    const bool formula =
        at != std::string_view::npos && std::string_view("=+-@\t\r\n|%").find(s[at]) != std::string_view::npos;

    return (formula ? "\"'" : "\"") + Text::replaceAll(s, "\"", "\"\"") + "\"";
}

std::string ResultFile::duration(std::int64_t s)
{
    if (s < 1)
    {
        return "under 1 s";
    }

    if (s < 60)
    {
        return std::to_string(s) + " s";
    }

    if (s < 3600)
    {
        return std::to_string(s / 60) + " min" + (s % 60 ? " " + std::to_string(s % 60) + " s" : "");
    }

    return std::to_string(s / 3600) + " h" + (s / 60 % 60 ? " " + std::to_string(s / 60 % 60) + " min" : "");
}

std::string ResultFile::summaryText(const Report& r, int ring)
{
    const Summary summary = r.summary(ring);
    std::string out = r.title + "\n" + (summary.complete() ? "" : "PARTIAL: ") + summary.progress() + "\n";

    if (!summary.complete())
    {
        out += "Outcomes so far: " + summary.outcomes() + "\n";
    }

    std::vector<std::string> codes;

    for (const auto& [code, n] : summary.exitCodes)
    {
        codes.push_back(std::to_string(code) + " on " + std::to_string(n));
    }

    if (!codes.empty())
    {
        out += "Exit codes: " + Text::join(codes, ", ") + "\n";
    }

    if (summary.typicalSeconds)
    {
        out += "Run time, as the server saw it: typically " + duration(*summary.typicalSeconds) + ", slowest " +
               duration(*summary.slowestSeconds) + " (" + summary.slowest + ")\n";
    }

    if (!summary.failedChecks.empty())
    {
        out += "Failed checks: " + Text::join(summary.failedChecks, "; ") + "\n";
    }

    for (std::size_t i = 0; i < r.rings.size(); ++i)
    {
        if (ring < 0 || int(i) == ring)
        {
            out += r.rings[i].text() + "\n";
        }
    }

    if (!r.rolloutProblem.empty())
    {
        out += "The rings can't be judged: " + r.rolloutProblem + "\n";
    }

    for (const Push& p : r.pushes)
    {
        if (p.removed)
        {
            out += "The server removed the command " + p.id + " and its results (retention).\n";
        }
    }

    for (const Push& p : r.pushes)
    {
        if (!p.known && !p.removed)
        {
            out += "The server no longer has the command " + p.id + " (it keeps the newest 500).\n";
        }
    }

    return out;
}

} // namespace updraft::results
