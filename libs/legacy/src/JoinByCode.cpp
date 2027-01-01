#include "updraft/legacy/JoinByCode.h"

#include "updraft/base/Crypto.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/discover/FoundPlace.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/legacy/ServerSearch.h"
#include "updraft/legacy/StateFile.h"
#include "updraft/model/EnrollCode.h"

#include <optional>

namespace updraft::legacy
{

using base::Json;
using discover::FleetPapers;

std::string JoinByCode::find(Host& host, const Json& own, const std::string& codeText, Fleet* fleet)
{
    std::string why;
    const auto code = EnrollCode::parse(codeText, &why);

    if (!code)
    {
        return why;
    }

    const auto answers = ServerSearch(host).whoMade(code->hash(), code->secret());

    if (answers.empty())
    {
        return "no fleet server on this network knows that code";
    }

    const auto& answer = answers.front();
    const auto server = Address::parse(answer.place().old, host.paths(), &why);

    if (!server)
    {
        return why;
    }

    // It is on this network, and a proxy is for what isn't: it would learn of the code, and can't get there.
    host.detour(server, server);

    const std::string ask = Json().set("code", code->hash()).dump();
    const auto in = Download::open(host, server->under("v1").under("fleet"), &why, &ask);
    const auto text = in ? Files::read(*in, server->text(), FleetPapers::kMaxBytes, &why) : std::nullopt;

    if (!text)
    {
        return why;
    }

    const auto papers = FleetPapers::read(Json::parse(*text).value_or(Json()));

    if (!papers)
    {
        return "the fleet server did not say which fleet it is";
    }

    const auto proven = papers->prove(*code, answer, own["machine_id"].asString(), host.now(), &why);

    if (!proven)
    {
        return why;
    }

    fleet->place = discover::FoundPlace(server->text(), answer.text()).dump();
    fleet->trust = proven->trust.toJson();
    fleet->settings =
        Json()
            .set("root_certificate", base::Crypto::toBase64(proven->root))
            .set("source", Json().set("url", answer.place().old + "/updates"))
            .set("report", Json().set("url", answer.place().old).set("commands", true).set("identify", true))
            .set("enroll_code", codeText);

    return {};
}

std::string JoinByCode::run(Host& host, const std::string& folder, const std::string& code)
{
    std::string none;
    Fleet fleet;
    std::string why = find(host, OwnFile::ownOf(host, folder, &none), code, &fleet);

    if (!why.empty())
    {
        host.detour({}, {});
        return why;
    }

    why = OwnFile::joinAs(host, folder, fleet.settings);
    return why.empty() ? remember(host, folder, fleet) : why;
}

// Where it is, with its proof: from the first request on, and after a start, it is asked there and past any proxy.
std::string JoinByCode::remember(Host& host, const std::string& folder, const Fleet& fleet)
{
    std::string why;
    const StateFile file(host, folder);
    auto state = file.load(&why);

    if (!state)
    {
        return why;
    }

    state->found = fleet.place;
    state->trust = fleet.trust;
    return file.save(*state, &why) ? std::string() : why;
}

std::string JoinByCode::finish(Host& host, const std::string& folder)
{
    std::string why;
    const Json own = OwnFile::ownOf(host, folder, &why);
    const std::string code = own["enroll_code"].asString();

    return code.empty() || own.contains("root_certificate") || own.contains("source") ? std::string()
                                                                                      : run(host, folder, code);
}

} // namespace updraft::legacy
