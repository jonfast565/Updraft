#include "updraft/sealed_script/PageReader.h"

#include "NoteText.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/TaskRun.h"
#include "updraft/model/SealedOutput.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <algorithm>

namespace updraft::sealed_script
{

using base::Json;
using base::Text;
using Note = PageReader::Note;

namespace
{

const NoteText kNotes[] =
{
    {
        Note::Opened,
        "opened",
        "Opened with your key."
    },
    {
        Note::Unchecked,
        "unchecked",
        "Nobody has vouched for this machine, so it may not have written this."
    },
    {
        Note::NoKey,
        "no-key",
        "Only whoever approved the script can read this."
    },
    {
        Note::Forged,
        "forged",
        "Part of what the server says did not come from the machine. That part is not shown."
    },
    {
        Note::Missing,
        "missing",
        "Part of it is missing."
    },
    {
        Note::Server,
        "server",
        "Opened by the fleet server, which could have changed it."
    },
    {
        Note::ServerPart,
        "server-part",
        "Opened by the fleet server, which could have changed it. Part of it is missing, or not from the machine."
    },
    {
        Note::Unproven,
        "unproven",
        "Not encrypted, and it can't be checked what was sent: this may not be from the machine."
    },
};

constexpr std::size_t kMaxMachineLetter = 256 * 1024;
constexpr const char* kPeople = "/admin/commands/";
constexpr const char* kAutomation = "/admin/automation/runs/";

}

std::string PageReader::parameter(const std::string& query, const std::string& name)
{
    for (const std::string& part : Text::split(query, '&'))
    {
        if (part.starts_with(name + "="))
        {
            return part.substr(name.size() + 1);
        }
    }

    return {};
}

std::string PageReader::noteName(Note n)
{
    for (const NoteText& x : kNotes)
    {
        if (x.note == n)
        {
            return x.name;
        }
    }

    return {};
}

std::string PageReader::text(const std::string& noteName)
{
    for (const NoteText& x : kNotes)
    {
        if (noteName == x.name)
        {
            return x.text;
        }
    }

    return {};
}

bool PageReader::addKey(const std::string& secretKey)
{
    if (secretKey.size() != base::Crypto::kSecretKeyBytes)
    {
        return false;
    }

    if (std::ranges::find(m_keys, secretKey) == m_keys.end())
    {
        m_keys.push_back(secretKey);
    }

    again();
    return true;
}

Json PageReader::read(const std::string& path, Json answer)
{
    static const std::string prefix = kPeople;
    static const std::string automation = kAutomation;

    if (!answer.isObject())
    {
        return answer;
    }

    if (path.starts_with(automation))
    {
        return openedByServer(path.substr(automation.size(), path.find('/', automation.size()) - automation.size()),
                              std::move(answer));
    }

    if (!path.starts_with(prefix))
    {
        return answer;
    }

    const std::size_t slash = path.find('/', prefix.size());
    const std::size_t mark = path.find('?');

    if (slash == std::string::npos)
    {
        return answer;
    }

    const std::string command = path.substr(prefix.size(), slash - prefix.size());
    const std::string what = path.substr(slash + 1, mark == std::string::npos ? mark : mark - slash - 1);

    if (what == "script")
    {
        return script(command, std::move(answer));
    }

    if (what != "output" || mark == std::string::npos)
    {
        return answer;
    }

    std::int64_t after = 0;
    const std::string query = path.substr(mark + 1);

    const std::string at = parameter(query, "after");
    if (!at.empty() && !Text::toInt64(at, &after))
    {
        return answer;
    }

    return output(command, parameter(query, "machine"), after, std::move(answer));
}

std::optional<Json> PageReader::chunk(const std::string& command, const std::string& machine, const Json& c,
                                      Progress* p) const
{
    const auto worse = [p](Note n)
    {
        p->worst = std::max(p->worst, n);
    };

    if (c["stream"].asString() != SealedOutput::kStream)
    {
        // clear text among sealed is the server's own
        p->clear = true;

        if (!p->sealed && !m_scripts.count(command) && !sent(command))
        {
            return c;
        }

        worse(Note::Forged);
        return std::nullopt;
    }

    p->sealed = true;

    if (p->clear)
    {
        worse(Note::Forged);
    }

    const SealedOutput::Place at
    {
        command,
        machine,
        c["seq"].asInt()
    };

    for (const std::string& k : m_keys)
    {
        bool mine = false;
        const auto piece = SealedOutput::open(at, c["data"].asString(), k, &mine);

        if (!piece && !mine)
        {
            continue;
        }

        const std::vector<std::string> keys = m_machineKeys ? m_machineKeys(machine) : std::vector<std::string>();

        if (!piece || (!keys.empty() && !piece->from(keys)))
        {
            worse(Note::Forged);
            return std::nullopt;
        }

        worse(keys.empty() ? Note::Unchecked : Note::Opened);

        if (piece->stream == SealedOutput::kEnd)
        {
            p->ended = true;
            p->outcome = Json::parse(piece->data).value_or(Json())["outcome"].asString();
            return std::nullopt;
        }

        return Json().set("seq", at.seq).set("stream", piece->stream).set("data", piece->data);
    }

    worse(Note::NoKey);
    return std::nullopt;
}

// Whether the server holds something back. Retention says itself what it removed; without a key nobody can tell.
bool PageReader::missing(const Progress& p, const Json& answer, bool gap, bool expected)
{
    if (answer.contains("removed") || p.worst == Note::NoKey)
    {
        return false;
    }

    const bool ran = answer["outcome"].asString() != "refused" && answer.contains("outcome");
    if (!p.sealed && !(expected && ran))
    {
        return false;
    }

    return gap || (answer["final"].asBool() && !answer["more"].asBool() && !p.ended);
}

Json PageReader::output(const std::string& command, const std::string& machine, std::int64_t after, Json answer)
{
    Progress& progress = m_progress[command + "/" + machine];

    if (answer["action"].asString() == "run-script")
    {
        m_scripts.insert(command); // machines take and send no other kind
    }

    Json chunks = Json::Array{};
    bool gap = false;

    std::int64_t last = after;
    for (const Json& c : answer["chunks"].array())
    {
        const std::int64_t seq = c["seq"].asInt();

        gap = gap || seq != last + 1;
        last = seq;

        if (auto open = chunk(command, machine, c, &progress))
        {
            chunks.push(std::move(*open));
        }
    }

    const bool lied = progress.ended && answer["final"].asBool() && answer.contains("outcome") &&
                      answer["outcome"].asString() != progress.outcome;

    if (missing(progress, answer, gap, m_scripts.count(command) > 0 || sent(command)))
    {
        progress.worst = std::max(progress.worst, Note::Missing);
    }

    if (lied)
    {
        progress.worst = Note::Forged;
    }

    answer.set("chunks", std::move(chunks));

    if (progress.clear && progress.worst == Note::None && !m_others.count(command))
    {
        return answer.set("sealed", noteName(Note::Unproven));
    }

    if (progress.worst != Note::None)
    {
        return answer.set("sealed", noteName(progress.worst));
    }

    answer.erase("sealed"); // only this reader says how a page was read, never the server
    return answer;
}

std::string PageReader::envelopePath(const std::string& command)
{
    return kPeople + base::Url::percentEncode(command) + "/envelope";
}

std::string PageReader::outputPath(const std::string& command, bool automatic)
{
    return (automatic ? kAutomation : kPeople) + base::Url::percentEncode(command) + "/output";
}

bool PageReader::sent(const std::string& command) const
{
    return m_sent.count(command) > 0 || m_sent.count(fleet::TaskRun::taskOf(command)) > 0;
}

bool PageReader::automatic(const std::string& command, const Json& envelope)
{
    using Kind = fleet::SentCommand::Kind;

    if (sent(command) || !m_trust)
    {
        return false;
    }

    if (m_automatic.count(command))
    {
        return true;
    }

    const Kind kind = fleet::SentCommand::kind(envelope["envelope"].dump(), command, m_trust());

    if (kind == Kind::Script)
    {
        m_scripts.insert(command);
    }

    if (kind == Kind::Other)
    {
        m_others.insert(command);
    }

    if (kind == Kind::AutomaticScript)
    {
        m_automatic.insert(command);
    }

    return kind == Kind::AutomaticScript;
}

// The server checked what the machine signed, or says so: nothing here can. How good it calls its own answer is not
// passed on.
Json PageReader::openedByServer(const std::string& command, Json answer) const
{
    const std::string said = answer["sealed"].asString();

    const bool ours = m_automatic.count(command) > 0 && !sent(command);
    if (!ours || said == noteName(Note::NoKey))
    {
        return answer.set("chunks", Json(Json::Array{})).set("sealed", noteName(ours ? Note::NoKey : Note::Forged));
    }

    const bool nothingYet = said.empty() && (!answer["final"].asBool() || answer["outcome"].asString() == "refused");
    if (answer["chunks"].size() == 0 && (nothingYet || answer.contains("removed")))
    {
        return answer.set("sealed", "");
    }

    const bool part = said == noteName(Note::Missing) || said == noteName(Note::Forged);

    return answer.set("sealed", noteName(part ? Note::ServerPart : Note::Server));
}

Json PageReader::script(const std::string& command, Json answer) const
{
    fleet::Command otherCommand;
    otherCommand.id = command;
    otherCommand.account = answer["account"].asString();
    otherCommand.sealedScript =
        base::Crypto::fromBase64Up(answer["sealed"].asString(), fleet::CommandCodec::kMaxSealedBytes).value_or("");
    const auto text = script(otherCommand);

    return text ? answer.set("script", fleet::Script::toJson(*text)) : answer;
}

std::optional<std::string> PageReader::letter(const std::string& about, const std::string& machine,
                                              const std::string& base64, std::string* why) const
{
    const std::string letter = base::Crypto::fromBase64Up(base64, kMaxMachineLetter).value_or("");
    const auto proofs = m_machineKeys(machine);
    *why = m_keys.empty() ? "no-key" : proofs.empty() ? "no-proof" : "forged";
    for (const std::string& key : m_keys)
    {
        bool mine = false;

        const auto with = [&](std::string_view a, std::string_view l)
        {
            auto opened = SealedLetter::open(key, a, l);

            mine = mine || opened.mine;
            return opened;
        };

        for (const std::string& proof : proofs)
        {
            std::string problem;
            if (auto text = fleet::MachineLetter::open(about, letter, with, proof, &problem))
            {
                return text;
            }
        }

        if (!proofs.empty() && !mine)
        {
            *why = "no-key";
        }
    }

    return std::nullopt;
}

std::optional<fleet::FileJob> PageReader::fileJob(const fleet::Command& c) const
{
    for (const std::string& k : m_keys)
    {
        if (auto job = ScriptSealer::openFileJob(c, k, nullptr))
        {
            return job;
        }
    }

    return std::nullopt;
}

std::optional<fleet::Script> PageReader::script(const fleet::Command& c) const
{
    for (const std::string& k : m_keys)
    {
        if (auto text = ScriptSealer::open(c, k, nullptr))
        {
            return text;
        }
    }

    return std::nullopt;
}

} // namespace updraft::sealed_script
