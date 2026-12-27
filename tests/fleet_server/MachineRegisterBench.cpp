#include "MachineRegisterBench.h"

#include "../accounts/AccountsServer.h"
#include "Hand.h"

using namespace updraft;

EnrolCode MachineRegisterBench::code(int uses, const std::string& only, std::chrono::hours lasts)
{
    const EnrolCode c = *EnrolCode::from(base::Crypto::randomBytes(EnrolCode::kHalf), maker.secretKey);
    base::Json o = base::Json()
                       .set("hash", c.hash())
                       .set("label", "Front desk")
                       .set("uses", uses)
                       .set("until", base::Time::toIso(base::Time::now() + lasts));

    if (!only.empty())
    {
        o.set("machine", only);
    }

    const auto a = s.call("POST", "/admin/enrolment/codes", "shared", o);
    REQUIRE_MESSAGE(a.status == 200, a.text);
    return c;
}

test::AccountsServer::Answer MachineRegisterBench::post(const std::string& path, const std::string& body,
                                                        const std::string& authorization)
{
    io::HttpRequest r;
    r.method = "POST";
    r.url = s.base() + path;
    r.body = body;
    r.setHeader("Content-Type", "application/json");
    r.setHeader("Authorization",
                authorization.empty() ? "none" : authorization); // or the test helper would sign it
    const auto a = test::Fetch::run(std::move(r));
    return { a.status, base::Json::parse(a.body).value_or(base::Json()), a.body };
}

test::AccountsServer::Answer MachineRegisterBench::join(Hand* m, const EnrolCode& c)
{
    const auto a = post("/v1/enrol", m->joining(c).dump(), {});

    if (a.status == 200)
    {
        m->realm = a.body["realm"].asString();
    }

    return a;
}

Hand MachineRegisterBench::joined(const std::string& machine)
{
    Hand m
    {
        machine,
        {}
    };

    const auto a = join(&m, code());
    REQUIRE_MESSAGE(a.status == 200, a.text);
    return m;
}

base::Json MachineRegisterBench::listed(const std::string& machine)
{
    const base::Json all = s.call("GET", "/admin/enrolment", "shared").body;
    for (const base::Json& m : all["machines"].array())
    {
        if (m["machine"].asString() == machine)
        {
            return m;
        }
    }

    return base::Json();
}
