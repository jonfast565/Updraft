// Mutated requests and descriptions of programs that ask to be connected to /mcp: refused with a reason, or within
// every limit.
#include "FuzzSupport.h"
#include "support/Test.h"
#include "updraft/accounts/AuthorizeRequest.h"
#include "updraft/accounts/ClientGrant.h"
#include "updraft/accounts/ClientMetadata.h"
#include "updraft/base/FormFields.h"
#include "updraft/base/Text.h"

using namespace updraft;
using namespace updraft::accounts;

class TstFuzzOauth
{
public:
    void forms()
    {
        ::updraft::test::Random rng(0x3D1);
        int read = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;
            const std::string text = mutate(rng, "flow=0123456789abcdef&user=pat&password=a+b%20%C3%A9&may_private=on");
            const auto f = base::FormFields::parse(text, &why);
            REQUIRE(bool(f) == why.empty());

            if (!f)
            {
                continue;
            }

            for (const char* n : { "flow", "user", "password" })
            {
                const std::string v = f->value(n);
                REQUIRE((base::Text::sanitizeUtf8(v) == v && v.find('\n') == std::string::npos &&
                         v.find('\0') == std::string::npos));
            }

            ++read;
        }

        REQUIRE(read > 10);
    }

    void requests()
    {
        ::updraft::test::Random rng(0x3D2);
        const std::string issuer = "https://fleet.example.com";
        const std::string good =
            "response_type=code&client_id=https%3A%2F%2Fclient.example%2Fc.json&redirect_uri=http%3A%2F%2F127.0.0.1%3A5000%2Fcallback&state=abc&code_challenge=E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"
            "&code_challenge_method=S256&resource=https%3A%2F%2Ffleet.example.com%2Fmcp&scope=read+private+run";
        int usable = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto r = AuthorizeRequest::parse(mutate(rng, good), issuer);
            REQUIRE(!r.scopes.contains(KeyScope::Run));

            if (!r.unusable.empty())
            {
                continue;
            }

            REQUIRE((ClientMetadata::idProblem(r.client).empty() && ClientMetadata::redirectOk(r.redirect)));
            REQUIRE(r.error.empty() == r.why.empty());

            if (r.error.empty())
            {
                REQUIRE((ClientGrant::allowed(r.scopes) && r.challenge.size() == 43));
            }

            ++usable;
        }

        REQUIRE(usable > 10);
    }

    void descriptions()
    {
        ::updraft::test::Random rng(0x3D3);
        const std::string id = "https://client.example/c.json";
        const std::string good =
            R"({"client_id":"https://client.example/c.json","client_name":"Helper","redirect_uris":["http://127.0.0.1/callback","https://client.example/back"],"grant_types":["authorization_code","refresh_token"],"token_endpoint_auth_method":"none"})";
        int read = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;
            const auto m = ClientMetadata::parse(mutate(rng, good), id, &why);
            REQUIRE(bool(m) == why.empty());

            if (!m)
            {
                continue;
            }

            REQUIRE((m->id == id && !m->name.empty() && m->name.size() <= 160 && !m->redirects.empty()));

            for (const std::string& r : m->redirects)
            {
                REQUIRE((ClientMetadata::redirectOk(r) && m->goesBackTo(r)));
            }

            ++read;
        }

        REQUIRE(read > 10);
    }
};

UPDRAFT_CASE(TstFuzzOauth, forms)
UPDRAFT_CASE(TstFuzzOauth, requests)
UPDRAFT_CASE(TstFuzzOauth, descriptions)
