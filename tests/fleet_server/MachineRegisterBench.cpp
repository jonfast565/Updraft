#include "MachineRegisterBench.h"

#include "../accounts/AccountsServer.h"
#include "Hand.h"

using namespace updraft;

EnrollCode MachineRegisterBench::code(int uses, const std::string& only, std::chrono::hours lasts)
{
    const EnrollCode code = *EnrollCode::from(base::Crypto::randomBytes(EnrollCode::kHalf), maker.secretKey);
    base::Json json = base::Json()
                          .set("hash", code.hash())
                          .set("label", "Front desk")
                          .set("uses", uses)
                          .set("until", base::Time::toIso(base::Time::now() + lasts));

    if (!only.empty())
    {
        json.set("machine", only);
    }

    const auto answer = s.call("POST", "/admin/enrollment/codes", s.anAdmin(), json);

    REQUIRE_MESSAGE(answer.status == 200, answer.text);
    return code;
}

test::AccountsServer::Answer MachineRegisterBench::post(const std::string& path, const std::string& body,
                                                        const std::string& authorization)
{
    io::HttpRequest request;
    request.method = "POST";
    request.url = s.base() + path;
    request.body = body;

    request.setHeader("Content-Type", "application/json");
    request.setHeader("Authorization",
                      authorization.empty() ? "none" : authorization); // or the test helper would sign it

    const auto result = test::Fetch::run(std::move(request));

    return { result.status, base::Json::parse(result.body).value_or(base::Json()), result.body };
}

test::AccountsServer::Answer MachineRegisterBench::join(Hand* m, const EnrollCode& c)
{
    const auto answer = post("/v1/enroll", m->joining(c).dump(), {});

    if (answer.status == 200)
    {
        m->realm = answer.body["realm"].asString();
    }

    return answer;
}

Hand MachineRegisterBench::joined(const std::string& machine)
{
    Hand hand
    {
        machine,
        {}
    };

    const auto joined = join(&hand, code());

    REQUIRE_MESSAGE(joined.status == 200, joined.text);
    return hand;
}

base::Json MachineRegisterBench::listed(const std::string& machine)
{
    const base::Json all = s.call("GET", "/admin/enrollment", s.anAdmin()).body;
    for (const base::Json& m : all["machines"].array())
    {
        if (m["machine"].asString() == machine)
        {
            return m;
        }
    }

    return base::Json();
}
