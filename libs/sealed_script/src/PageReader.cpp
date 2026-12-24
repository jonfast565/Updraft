#include "updraft/sealed_script/PageReader.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/model/SealedOutput.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <algorithm>

namespace updraft::sealed_script {

using base::Json;
using base::Text;
using Note = PageReader::Note;

namespace {

struct NoteText { Note note; const char *name, *text; };
const NoteText kNotes[] = {
    {Note::Opened, "opened", "Opened with your key."},
    {Note::Unchecked, "unchecked", "Nobody has vouched for this machine: it can't be told whether it wrote this."},
    {Note::NoKey, "no-key", "Only whoever signed the script can read this."},
    {Note::Forged, "forged", "Part of what the server says did not come from the machine. That part is not shown."},
    {Note::Missing, "missing", "Part of it is missing."},
};

std::string parameter(const std::string &query, const std::string &name)
{
    for (const std::string &part : Text::split(query, '&'))
        if (part.starts_with(name + "=")) return part.substr(name.size() + 1);
    return {};
}

} // namespace

std::string PageReader::noteName(Note n)
{
    for (const NoteText &x : kNotes) if (x.note == n) return x.name;
    return {};
}

std::string PageReader::text(const std::string &noteName)
{
    for (const NoteText &x : kNotes) if (noteName == x.name) return x.text;
    return {};
}

bool PageReader::addKey(const std::string &secretKey)
{
    if (secretKey.size() != base::Crypto::kSecretKeyBytes) return false;
    if (std::find(m_keys.begin(), m_keys.end(), secretKey) == m_keys.end()) m_keys.push_back(secretKey);
    again();
    return true;
}

Json PageReader::read(const std::string &path, Json answer)
{
    static const std::string prefix = "/admin/commands/";
    if (!path.starts_with(prefix) || !answer.isObject()) return answer;
    const std::size_t slash = path.find('/', prefix.size()), mark = path.find('?');
    if (slash == std::string::npos) return answer;
    const std::string command = path.substr(prefix.size(), slash - prefix.size()), what = path.substr(slash + 1, mark == std::string::npos ? mark : mark - slash - 1);
    if (what == "script") return script(command, std::move(answer));
    if (what != "output" || mark == std::string::npos) return answer;
    std::int64_t after = 0;
    const std::string query = path.substr(mark + 1), at = parameter(query, "after");
    if (!at.empty() && !Text::toInt64(at, &after)) return answer;
    return output(command, parameter(query, "machine"), after, std::move(answer));
}

std::optional<Json> PageReader::chunk(const std::string &command, const std::string &machine, const Json &c, Progress *p) const
{
    const auto worse = [p](Note n) { p->worst = std::max(p->worst, n); };
    if (c["stream"].asString() != SealedOutput::kStream) {   // clear text among sealed is the server's own
        p->clear = true;
        if (!p->sealed && !m_expected.count(command)) return c;
        worse(Note::Forged);
        return std::nullopt;
    }
    p->sealed = true;
    if (p->clear) worse(Note::Forged);
    const SealedOutput::Place at{command, machine, c["seq"].asInt()};
    for (const std::string &k : m_keys) {
        bool mine = false;
        const auto piece = SealedOutput::open(at, c["data"].asString(), k, &mine);
        if (!piece && !mine) continue;
        const std::vector<std::string> keys = m_machineKeys ? m_machineKeys(machine) : std::vector<std::string>();
        if (!piece || (!keys.empty() && !piece->from(keys))) { worse(Note::Forged); return std::nullopt; }
        worse(keys.empty() ? Note::Unchecked : Note::Opened);
        if (piece->stream == SealedOutput::kEnd) {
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
bool PageReader::missing(const Progress &p, const Json &answer, bool gap, bool expected)
{
    if (answer.contains("removed") || p.worst == Note::NoKey) return false;
    const bool ran = answer["outcome"].asString() != "refused" && answer.contains("outcome");
    if (!p.sealed && !(expected && ran)) return false;
    return gap || (answer["final"].asBool() && !answer["more"].asBool() && !p.ended);
}

Json PageReader::output(const std::string &command, const std::string &machine, std::int64_t after, Json answer)
{
    Progress &p = m_progress[command + "/" + machine];
    if (answer["action"].asString() == "run-script") m_expected[command] = true;   // machines take and send no other kind
    Json chunks = Json::Array{};
    bool gap = false;
    std::int64_t last = after;
    for (const Json &c : answer["chunks"].array()) {
        const std::int64_t seq = c["seq"].asInt();
        gap = gap || seq != last + 1;
        last = seq;
        if (auto open = chunk(command, machine, c, &p)) chunks.push(std::move(*open));
    }
    const bool lied = p.ended && answer["final"].asBool() && answer.contains("outcome") && answer["outcome"].asString() != p.outcome;
    if (missing(p, answer, gap, m_expected.count(command) > 0)) p.worst = std::max(p.worst, Note::Missing);
    if (lied) p.worst = Note::Forged;
    answer.set("chunks", std::move(chunks));
    return p.worst == Note::None ? answer : answer.set("sealed", noteName(p.worst));
}

Json PageReader::script(const std::string &command, Json answer) const
{
    fleet::Command c;
    c.id = command;
    c.account = answer["account"].asString();
    c.sealedScript = base::Crypto::fromBase64Up(answer["sealed"].asString(), fleet::CommandCodec::kMaxSealedBytes).value_or("");
    const auto text = script(c);
    return text ? answer.set("script", fleet::Script::toJson(*text)) : answer;
}

std::optional<fleet::Script> PageReader::script(const fleet::Command &c) const
{
    for (const std::string &k : m_keys)
        if (auto text = ScriptSealer::open(c, k, nullptr)) return text;
    return std::nullopt;
}

} // namespace updraft::sealed_script
