#include "Cosign.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/keys/SigningKey.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>

using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using namespace updraft::fleet;

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 2;
int fail(const std::string &why) { std::cerr << "error: " << why << "\n"; return kFail; }
const std::string kTooOld = " (a fleet server from before second signatures cannot hold a command for one)";
}

CommandKeys Cosign::keys(const std::string &file, std::string *error)
{
    const char *env = std::getenv("UPDRAFT_COMMAND_KEYS");
    const std::string path = !file.empty() ? file : env ? env : "";
    error->clear();
    if (path.empty()) return {};
    std::string why;
    auto k = CommandKeys::load(path, &why);
    if (!k) *error = "--keys: " + path + ": " + why;
    return k.value_or(CommandKeys{});
}

std::string Cosign::pushProblem(const CommandKeys &keys, CommandAction action, const std::string &secretKey, bool cosign)
{
    if (keys.empty()) return {};
    const std::string why = keys.signingProblem(action, KeyFingerprint::of(CommandSigner::publicKeyOf(secretKey)), cosign);
    return why.ends_with("needs two signatures.") ? why + " Add --cosign to leave it waiting for the second person." : why;
}

std::int64_t Cosign::highestWaitingSerial(const Json &answer)
{
    std::int64_t best = 0;
    for (const CommandReview &r : CommandReview::openAll(answer, {}, nullptr)) best = std::max(best, r.command().serial);
    return best;
}

int Cosign::pushFirst(const Call &call, const Command &c, const std::string &secretKey, bool dryRun)
{
    const std::string envelope = CommandSigner::signFirst(c, secretKey);
    if (envelope.empty()) return fail("could not sign the command with that key");
    if (dryRun) { std::cout << envelope << "\n"; return kOk; }
    Json body;
    body.set("envelope", Json::parse(envelope).value_or(Json())).set("public_key", updraft::base::Crypto::toBase64(CommandSigner::publicKeyOf(secretKey)));
    std::string why;
    const auto sent = call("POST", "/admin/pending", body.dump(), &why);
    if (!sent) return fail(why + (Text::contains(why, "404") ? kTooOld : ""));
    std::cout << "waiting for a second signature: " << c.id << " (serial " << c.serial << "), until " << Time::toIso(c.expires) << "\n"
              << "no machine gets it before another person has run: updraftctl fleet cosign " << c.id << " --key THEIR_KEY --keys KEYS_FILE\n";
    return kOk;
}

std::optional<std::vector<CommandReview>> Cosign::waiting(std::string *error, Json *raw) const
{
    const CommandKeys known = keys(m_opt.keysFile, error);
    if (!error->empty()) return std::nullopt;
    const auto answer = m_call("GET", "/admin/pending", {}, error);
    if (!answer) { if (Text::contains(*error, "404")) *error += kTooOld; return std::nullopt; }
    if (raw) *raw = *answer;
    int unreadable = 0;
    auto list = CommandReview::openAll(*answer, known, &unreadable);
    if (unreadable > 0) std::cerr << "warning: " << unreadable << " waiting command(s) this version cannot read were left out\n";
    return list;
}

int Cosign::pending() const
{
    std::string why;
    Json raw;
    const auto list = waiting(&why, &raw);
    if (!list) return fail(why);
    if (m_opt.json) { std::cout << raw.dump(4) << "\n"; return kOk; }
    if (list->empty()) { std::cout << "nothing is waiting for a second signature\n"; return kOk; }
    for (const CommandReview &r : *list) {
        const std::string problem = r.problem(Time::now());
        std::cout << r.command().id << "  " << CommandCodec::actionName(r.command().action) << "  " << CommandReview::targetsText(r.command()) << "  signed first by "
                  << r.firstText() << "  until " << Time::toIso(r.command().expires) << "\n";
        if (!problem.empty()) std::cout << "    " << problem << "\n";
    }
    return kOk;
}

// All of it, from the signed bytes; long texts (a script, answer files) in full, each line marked so that nothing in
// them can pass for a line of this program's own.
void Cosign::print(const CommandReview &r)
{
    std::cout << "What you are asked to sign:\n";
    for (const CommandReview::Fact &f : r.facts()) std::cout << "  " << f.name << ": " << Text::replaceAll(f.value, "\n", "\n      ") << "\n";
    for (const CommandReview::Fact &t : r.texts()) std::cout << "\n" << t.name << ":\n  | " << Text::replaceAll(t.value, "\n", "\n  | ") << "\n";
    std::cout << std::endl;
}

bool Cosign::confirmed(const std::string &question) const
{
    if (m_opt.yes) return true;
    std::cout << question << " Type yes to go on: " << std::flush;
    std::string answer;
    return std::getline(std::cin, answer) && Text::lower(Text::trimmed(answer)) == "yes";
}

int Cosign::cosign() const
{
    if (m_opt.id.empty()) { std::cerr << "error: cosign needs the command's id (updraftctl fleet pending)\n"; return kUsage; }
    std::string why;
    if (keys(m_opt.keysFile, &why).empty()) {
        std::cerr << "error: " << (why.empty() ? "cosign needs --keys FILE (or UPDRAFT_COMMAND_KEYS): the operators' public keys, to check who signed first" : why) << "\n";
        return kUsage;
    }
    const auto key = updraft::keys::SigningKey::find(m_opt.keyFile, updraft::keys::Role::Commands);
    if (!key.ok()) { std::cerr << "error: " << key.error << "\n"; return kUsage; }
    const auto list = waiting(&why);
    if (!list) return fail(why);
    const auto r = std::find_if(list->begin(), list->end(), [&](const CommandReview &x) { return x.command().id == m_opt.id; });
    if (r == list->end()) return fail("no command " + m_opt.id + " is waiting (it may have expired, or been approved or declined)");
    print(*r);
    if (const std::vector<std::string> older = r->overtakes(*list); !older.empty())
        std::cout << "note: older commands wait for some of the same machines, which will refuse them once this one has run: " << Text::join(older, ", ") << "\n";
    if (const std::string problem = r->problem(Time::now()); !problem.empty()) return fail(problem);
    if (!confirmed("Sign it, so that these machines run it?")) { std::cout << "not signed; it still waits (updraftctl fleet decline " << m_opt.id << " withdraws it)\n"; return kFail; }
    const CommandReview::Approval a = r->approve(key.key, Time::now());   // the bytes shown above, not fetched again
    if (a.body.empty()) return fail(a.error);
    if (!m_call("POST", "/admin/pending/" + m_opt.id + "/cosign", a.body, &why)) return fail(why);
    std::cout << "signed: " << m_opt.id << " has both signatures; machines pick it up at their next report\n";
    return kOk;
}

int Cosign::decline() const
{
    if (m_opt.id.empty()) { std::cerr << "error: decline needs the command's id (updraftctl fleet pending)\n"; return kUsage; }
    if (!CommandCodec::validId(m_opt.id)) return fail("that is not a command id");
    if (!confirmed("Take " + m_opt.id + " off the list?")) { std::cout << "nothing changed\n"; return kFail; }
    std::string why;
    if (!m_call("POST", "/admin/pending/" + m_opt.id + "/decline", "{}", &why)) return fail(why);
    std::cout << "declined: " << m_opt.id << " is off the server's list; without a second signature no machine will run it\n";
    return kOk;
}
