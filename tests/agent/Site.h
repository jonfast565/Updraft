// +--------------------------------------------------------------------------------------------------+
// | File:        Site.h                                                                              |
// | Description: A site of a fleet whose server gives machines their certificates.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../fuzz/FuzzSupport.h"
#include "Fixture.h"
#include "support/Fetch.h"
#include "support/Joined.h"
#include "updraft/agent/NearbyPass.h"
#include "updraft/base/Crypto.h"

using namespace updraft;
using namespace updraft::agent;

// A site of a fleet whose server gives machines their certificates.
struct Site
{
    Fixture f;
    std::string server = f.fleet.service("server-1", { Right::kPolicy });
    std::map<std::string, base::Crypto::KeyPair> keys;

    // It joined: its key and certificate are in its state folder.
    void joined(const AgentConfig& c)
    {
        const std::string id = Fixture::machineHash(c);
        std::string why;
        const auto key = keys.try_emplace(id, base::Crypto::generateKeyPair()).first->second;
        const auto me = test::Joined::in(c.stateDir, id, key);

        REQUIRE_MESSAGE(me->keepCertificate(base::Crypto::toBase64(certificate(id, key).der()), &why), why);
    }

    certs::Certificate certificate(const std::string& id, const base::Crypto::KeyPair& key,
                                   std::chrono::hours days = 3000 * test::TestFleet::kDay)
    {
        return f.fleet.machine("server-1", server, id, key.publicKey, days);
    }

    static std::string pass(const certs::Certificate& c, const std::string& secret, const std::string& path,
                            base::TimePoint now = base::Time::now())
    {
        const auto resources = [&](std::string_view t)
        {
            return Signature::make(DocumentKind::Nearby, t, secret)->signature;
        };

        return NearbyPass::header(c.der(), path, now, resources);
    }

    // What any machine of this fleet would send.
    std::string pass(const std::string& path)
    {
        const auto key = base::Crypto::generateKeyPair();

        return pass(certificate(std::string(32, 'd'), key), key.secretKey, path);
    }

    test::Fetch::Answer ask(const std::string& method, const std::string& base, const std::string& path,
                            const std::string& body = {})
    {
        return raw(method, base, path, pass(path), body);
    }

    static test::Fetch::Answer raw(const std::string& method, const std::string& base, const std::string& path,
                                   const std::string& authorization, const std::string& body = {});
};
