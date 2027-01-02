#include "updraft/legacy/Membership.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/legacy/ServerSearch.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/HelpState.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/MachineProof.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace updraft::legacy
{

using base::Crypto;
using base::Json;
using discover::FleetPapers;
using discover::FoundPlace;

namespace
{

constexpr std::size_t kMaxHello = 4096;

}

Address Membership::place(const Config& c)
{
    return c.report.server->under("v1").under("old");
}

bool Membership::goTo(const FoundPlace& place)
{
    std::string why;
    const auto there = place.place(m_config.report.server->text(), m_trust, m_machine, m_host.now());
    const auto address = there ? Address::parse(there->old, m_host.paths(), &why) : std::nullopt;
    const bool good = address && address->kind() == Address::Kind::Http;

    m_host.detour(m_config.report.server, good ? address : std::nullopt);
    return good;
}

void Membership::goWhereItWas()
{
    if (!m_state.found.empty())
    {
        goTo(FoundPlace::parse(m_state.found));
    }
}

std::string Membership::findServer()
{
    if (!m_server.empty())
    {
        return {};
    }

    const std::string why = greet();

    return why.empty() || !m_config.report.find ? why : search(why);
}

// It does not answer, or somebody else has its address by now: the address in the settings, if it was not there, and
// then whoever says that they are it.
std::string Membership::search(const std::string& why)
{
    // not when it was there: without the entry a proxy would be asked
    if (m_host.detours(*m_config.report.server) && !m_host.wayIs(*m_config.report.server))
    {
        m_host.detour({}, {});

        if (greet().empty())
        {
            m_state.found.clear();
            return save();
        }
    }

    const std::string& secret = m_state.member.key.empty() ? m_config.enrollCode : m_state.member.key;
    const auto answer = m_trust.file() ? ServerSearch(m_host).server(m_trust, m_machine, secret) : std::nullopt;
    const FoundPlace found =
        answer ? FoundPlace(m_config.report.server->text(), answer->text()) : FoundPlace::parse(m_state.found);

    if (!answer || !goTo(found) || !greet().empty())
    {
        goTo(FoundPlace::parse(m_state.found)); // the next time it begins there again
        return why;
    }

    m_state.found = found.dump();
    return save();
}

// Which key it has is only its own word: the trust file says whether that is one of the fleet's servers.
std::string Membership::greet()
{
    std::string why;
    const auto hello = Files::read(m_host, place(m_config), kMaxHello, &why);

    if (!hello)
    {
        return why;
    }

    const auto key =
        Crypto::fromBase64(Json::parse(*hello).value_or(Json())["key"].asString(), Crypto::kPublicKeyBytes);

    why = key ? m_trust.serverProblem(*key, m_machine, m_host.now()) : "not a fleet server";

    if (key && !why.empty() && isVouched(*key))
    {
        why = m_trust.serverProblem(*key, m_machine, m_host.now());
    }

    if (why.empty())
    {
        m_server = *key;
    }

    return why.empty() ? why : m_config.report.server->text() + ": " + why;
}

// Whoever made the code said which server it is for, in a way that only this computer can check.
bool Membership::isVouched(const std::string& key)
{
    std::string why;
    const auto code = EnrollCode::parse(m_config.enrollCode, &why);

    if (!code || m_state.member.code == code->hash())
    {
        return false;
    }

    const std::string ask = Json().set("code", code->hash()).dump();
    const auto in = Download::open(m_host, m_config.report.server->under("v1").under("fleet"), &why, &ask);
    const auto text =
        in ? Files::read(*in, m_config.report.server->text(), FleetPapers::kMaxBytes, &why) : std::nullopt;
    const auto papers = text ? FleetPapers::read(Json::parse(*text).value_or(Json())) : std::nullopt;

    if (!papers || !code->vouchesFor(VouchedServer
    {
        papers->account,
        key
    }, papers->serverCheck))
    {
        return false;
    }

    m_trust.vouchFor({ papers->account, key });
    m_state.trust = m_trust.toJson(); // kept with the rest once it has joined
    return true;
}

std::string Membership::authorization(const std::string& path, const std::string& body)
{
    State::Member& me = m_state.member;

    if (path == "/v1/enroll")
    {
        return {};
    }

    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(m_host.now().time_since_epoch()).count();
    MachineProof proof;
    proof.machine = me.machine;
    proof.run = me.run;
    proof.counter = me.counter = std::max<std::int64_t>(me.counter + 1, now);
    const std::int64_t began = m_host.uptimeMilliseconds();
    std::string header = proof.header({ "POST", path, body }, me.realm, me.key);

    m_signing = std::max<std::int64_t>(0, m_host.uptimeMilliseconds() - began);
    return header;
}

const std::string& Membership::sharedWith(const std::string& mySecret)
{
    if (m_shared.mine != mySecret || m_shared.server != m_server)
    {
        m_shared = { mySecret, m_server, Crypto::agree(mySecret, m_server) };
    }

    return m_shared.key;
}

std::string Membership::post(const std::string& path, const Json& body, SealedPost::Answer* out)
{
    const State::Member& me = m_state.member;
    const std::string text = body.dump();
    const std::string proof = authorization(path, text);
    const std::string& mine = path == "/v1/enroll" ? me.next : me.key;

    if (mine.size() != Crypto::kSecretKeyBytes)
    {
        return "this computer has no key";
    }

    const auto sent =
        SealedPost::seal({ path, proof, text }, std::string_view(mine).substr(32), m_server, sharedWith(mine));

    if (!sent)
    {
        return "the server's key cannot be used";
    }

    std::string why;
    const auto answer = m_line.post(place(m_config), sent->text, SealedPost::kMaxBytes, &why);

    if (!answer)
    {
        return why;
    }

    auto otherAnswer = SealedPost::openAnswer(*answer, sent->answerKey, &why);

    if (!otherAnswer)
    {
        return why;
    }

    *out = std::move(*otherAnswer);

    return {};
}

std::string Membership::ask(const std::string& path, const Json& body, SealedPost::Answer* out)
{
    if (std::string why = post(path, body, out); !why.empty())
    {
        return why;
    }

    if (!out->run.empty())
    {
        m_state.member.run = out->run;
    }

    return save(); // before the next request: a run that was used and forgotten looks like a copy of this computer
}

// Several a second, so the server names no new run with them, and nothing has to be written to the disk each time.
std::string Membership::quick(const std::string& path, const Json& body, int* status, Json* answer)
{
    SealedPost::Answer otherAnswer;
    std::string why = post(path, body, &otherAnswer);

    if (why.empty() && otherAnswer.status == 409 && otherAnswer.body["next"].integer())
    {
        // the clock went back
        m_state.member.counter = std::max(m_state.member.counter, *otherAnswer.body["next"].integer() - 1);
        why = post(path, body, &otherAnswer);
    }

    *status = otherAnswer.status;
    *answer = std::move(otherAnswer.body);

    return why;
}

std::string Membership::relay(const std::string& session, const Json& body, int* status, Json* answer)
{
    return quick("/v1/desk/" + session + "/agent", body, status, answer);
}

std::unique_ptr<DeskWire> Membership::line(const std::string& session, const std::string& link,
                                           const std::string& ticket)
{
    const std::string path = "/v1/desk/" + session + "/agent";
    const std::string text = Json().set("link", link).set("ticket", ticket).dump();
    const std::string proof = authorization(path, text);
    const std::string& mine = m_state.member.key;
    const auto sent =
        SealedPost::seal({ path, proof, text }, std::string_view(mine).substr(32), m_server, sharedWith(mine));
    std::string why;

    return sent ? DeskWire::open(m_host, place(m_config), sent->text, link,
                                 LineProof(sharedWith(mine), sent->text, LineProof::End::Machine), &why)
                : nullptr;
}

std::string Membership::files(const std::string& what, const Json& body, int* status, Json* answer)
{
    return quick("/v1/files/" + what, body, status, answer);
}

void Membership::tellNow(const Json& report)
{
    std::vector<Json> one{ report };

    send(one);
}

std::string Membership::join()
{
    std::string why;
    const auto code = EnrollCode::parse(m_config.enrollCode, &why);

    if (!code)
    {
        return why;
    }

    State::Member& me = m_state.member;
    const State::Member before = me;
    me.machine = m_machine;
    me.next = code->keyFor(m_machine).secretKey; // the same again when the answer got lost
    SealedPost::Answer answer;

    why = ask("/v1/enroll", code->request(m_machine, me.next), &answer);

    if (why.empty() && answer.status != 200)
    {
        why = answer.body["message"].asString().empty() ? "the server refused" : answer.body["message"].asString();
    }

    if (why.empty() && answer.body["realm"].asString().empty())
    {
        why = "the server's answer is not valid";
    }

    if (!why.empty())
    {
        me = before;
        return why;
    }

    me.realm = answer.body["realm"].asString();
    me.key = std::exchange(me.next, {});
    me.code = code->hash();
    me.run = Crypto::toHex(Crypto::hmacSha256("updraft first run", me.key)).substr(0, 16);
    me.made = m_host.now();
    m_state.toldAt.reset(); // this server knows nothing of it yet
    return save();
}

std::string Membership::renew(const std::string& random)
{
    State::Member& me = m_state.member;

    if (me.next.empty())
    {
        if (random.empty() || m_host.now() < me.made + MachineKey::kRenewAfter)
        {
            return {};
        }

        me.next = Crypto::keyPairFrom(Crypto::hmacSha256("updraft next machine key " + random, me.key.substr(0, 32)))
                      .secretKey;

        if (const std::string why = save(); !why.empty())
        {
            return why; // it is known here before anybody hears of it
        }
    }

    SealedPost::Answer answer;

    const std::string why =
        ask("/v1/renew", Json().set("statement", MachineKey::make(me.machine, me.next, me.key)), &answer);
    if (!why.empty())
    {
        return why;
    }

    if (answer.status != 200)
    {
        return "the server did not take the new key: " + answer.body["message"].asString();
    }

    me.before = std::exchange(me.key, std::exchange(me.next, {}));
    me.made = m_host.now();
    return save();
}

std::string Membership::say(const Json& body, SealedPost::Answer* out)
{
    std::string why = ask("/v1/report", body, out);
    if (!why.empty() || out->status != 409 || !out->body["next"].integer())
    {
        return why;
    }

    m_state.member.counter = std::max(m_state.member.counter, *out->body["next"].integer() - 1); // the clock went back
    return ask("/v1/report", body, out);
}

bool Membership::settings(const Json& answer)
{
    if (m_config.own.empty())
    {
        return false;
    }

    SettingsKeeper keeper = SettingsKeeper::parse(m_state.settings);
    const std::string before = keeper.dump();

    keeper.reached();
    m_reached = true;

    const auto works = [this](const SettingsKeeper& with, std::string* why)
    {
        return CentralSettings::with(m_config.own, with, m_host, why).has_value();
    };

    const auto taken = keeper.take(answer["settings"], m_trust, m_machine, m_host.now(), works);

    if (keeper.dump() != before)
    {
        m_state.settings = keeper.dump();
    }

    return taken.restart;
}

void Membership::heard(const Json& answer)
{
    if (const auto items = FleetAdvice::read(answer["advice"]))
    {
        m_state.advice = { *items, m_host.now() };
    }

    const auto states = HelpState::read(answer["help"]);
    for (const HelpState& state : states.value_or(std::vector<HelpState>()))
    {
        noteHelp(state.id, HelpState::name(state.state));
    }
}

void Membership::noteHelp(const std::string& id, const std::string& state)
{
    for (State::Help& help : m_state.help)
    {
        if (help.id == id)
        {
            help.state = state;
        }
    }
}

std::string Membership::send(std::vector<Json>& records)
{
    constexpr std::size_t kMost = SealedPost::kMaxBytes / 2; // of text: it grows by a third when it is sealed
    std::size_t sent = 0;
    std::string why;

    while (why.empty() && sent < records.size())
    {
        Json some = Json::Array{};
        std::size_t next = sent;

        for (std::size_t bytes = 0;
             next < records.size() && some.size() < 100 && (bytes += records[next].dump().size()) < kMost; ++next)
        {
            some.push(records[next]);
        }

        SealedPost::Answer answer;

        why = say(Json().set("machine", m_machine).set("commands", false).set("reports", std::move(some)), &answer);

        if (why.empty() && answer.status != 200)
        {
            why = "The fleet server refused: " + answer.body["message"].asString();
        }

        if (why.empty())
        {
            sent = std::max(next, sent + 1); // one that is too large would hold up the rest for good
        }
    }

    records.erase(records.begin(), records.begin() + std::ptrdiff_t(sent));
    return why;
}

// "" or why this computer is none.
std::string Membership::beMember()
{
    std::string why = findServer();

    if (!why.empty())
    {
        return why;
    }

    const State::Member& me = m_state.member;

    const auto code = m_config.enrollCode.empty() ? std::nullopt : EnrollCode::parse(m_config.enrollCode, &why);
    if (code && (!me.joined() || me.machine != m_machine || me.code != code->hash()))
    {
        if (why = join(); !why.empty())
        {
            return "This computer could not join: " + why;
        }
    }

    return me.joined() && me.machine == m_machine
               ? std::string()
               : "This computer has not joined the fleet: it needs an enrollment code";
}

// What is new here: `about` when the server doesn't know it yet, and the reports that wait.
base::Json Membership::news(const Json& about, bool tell) const
{
    Json reports = Json::Array{};

    for (const Json& record : about.array())
    {
        if (tell)
        {
            reports.push(record);
        }
    }

    for (const std::string& record : m_state.unsent)
    {
        if (auto parsed = Json::parse(record))
        {
            reports.push(std::move(*parsed));
        }
    }

    return reports;
}

base::Json Membership::request(const Json& reports, const Commands& commands, bool take) const
{
    const SettingsKeeper keeper = SettingsKeeper::parse(m_state.settings);
    Json seen = keeper.seen(m_config.locks);
    Json groups = Json::Array{};
    Json ignored = Json::Array{};

    for (const std::string& group : m_config.hostGroups)
    {
        groups.push(group);
    }

    for (const std::string& path : CentralSettings::ignored(keeper, m_host))
    {
        ignored.push(path);
    }

    if (ignored.size() > 0)
    {
        seen.set("ignored", std::move(ignored));
    }

    Json all = Json()
                   .set("machine", m_machine)
                   .set("host_groups", std::move(groups))
                   .set("commands", false)
                   .set("settings_seen", std::move(seen))
                   .set("reports", reports);

    if (m_config.selfService.help)
    {
        all.set("help_seen", std::string()); // the server says what became of requests
    }

    if (take)
    {
        commands.describe(&all);
    }

    return all;
}

std::string Membership::talk(const Json& about, Commands& commands, bool take, bool* newSettings)
{
    *newSettings = m_reached = false;

    if (!m_config.report.server)
    {
        return {};
    }

    std::string why = beMember();

    if (!why.empty())
    {
        return why;
    }

    if (why = send(commands.output()); !why.empty())
    {
        return why; // before the results, which end a command's output
    }

    const std::string now = Crypto::sha256Hex(about.dump());
    const bool tell = now != m_state.told || !m_state.toldAt ||
                      m_host.now() - *m_state.toldAt >= std::chrono::hours(24) || m_host.now() < *m_state.toldAt;
    SealedPost::Answer answer;

    if (why = say(request(news(about, tell), commands, take), &answer); !why.empty())
    {
        return why;
    }

    if (answer.status != 200)
    {
        return save(), "The fleet server refused: " + answer.body["message"].asString();
    }

    m_state.unsent.clear();

    if (tell)
    {
        m_state.told = now;
        m_state.toldAt = m_host.now();
    }

    heard(answer.body);

    const std::string seen = m_state.settings;
    *newSettings = settings(answer.body);

    if (why = save(); !why.empty())
    {
        *newSettings = false;

        m_state.settings = seen;
        return why;
    } // not kept, not used

    m_tickets = answer.body["tickets"];

    if (take && !*newSettings)
    {
        commands.take(answer.body["commands"]);
    }

    // That settings were refused, or work, is told at once, not at the next check.
    if (!*newSettings && m_state.settings != seen)
    {
        SealedPost::Answer more;

        say(request(Json::Array{}, commands, false), &more);
    }

    return renew(answer.random);
}

bool Membership::waitsForHelp() const
{
    const auto open = [](const State::Help& help)
    {
        return help.state != HelpState::name(HelpState::State::Closed);
    };

    return std::ranges::any_of(m_state.help, open);
}

Waiting Membership::hear(const Commands& commands, const Json& editions)
{
    const State::Member& me = m_state.member;
    if (!m_config.report.live || !m_config.report.server || !me.joined() || me.machine != m_machine)
    {
        return {};
    }

    Waiting out
    {
        .end = Waiting::End::Failed
    };

    if (m_server.empty() && !greet().empty())
    {
        return out;
    }

    Json about = request(Json(Json::Array{}), commands, true);

    if (!editions.isNull())
    {
        about.set("updates_seen", editions);
    }

    if (!waitsForHelp())
    {
        about.set("help_seen", Json());
    }

    int status = 0;
    Json answer;

    if (!quick("/v1/live", about, &status, &answer).empty() || status != 200 || !answer["waiting"].isObject())
    {
        m_server.clear(); // another one may have its address by the next time
        return out;
    }

    out.end = Waiting::End::Answered;
    out.again = answer["again"].integer().value_or(0);
    out.signing = m_signing;

    if (answer["waiting"].size() > 0)
    {
        out.what = Crypto::sha256Hex(answer["waiting"].dump()).substr(0, 16);
    }

    return out;
}

// Written beside it first, so a computer that stops on the way still has the settings (CentralSettings::load).
std::string Membership::dropCode(Host& host, const std::string& folder)
{
    std::string why;
    const auto text = Files::read(host, CentralSettings::fileOf(host, folder), Config::kMaxBytes, &why);
    const auto parsed = text ? Json::parse(*text, &why) : std::nullopt;

    if (!parsed || !parsed->contains("enroll_code"))
    {
        return why;
    }

    Json::Object rest = parsed->object();

    rest.erase("enroll_code");
    return OwnFile::write(host, folder, Json(std::move(rest)).dump(2) + "\n");
}

} // namespace updraft::legacy
