// +--------------------------------------------------------------------------------------------------+
// | File:        Hand.h                                                                              |
// | Description: A machine that does by hand what the agent does.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/MachineProof.h"

using namespace updraft;

// A machine that does by hand what the agent does.
struct Hand
{
    std::string machine;
    std::string realm;
    base::Crypto::KeyPair key = base::Crypto::generateKeyPair();
    std::string run = "00000000000000b1";
    std::int64_t counter = 1'000'000;

    base::Json joining(const EnrolCode& c) const
    {
        return base::Json()
            .set("code", base::Crypto::toBase64(c.open()))
            .set("statement", MachineKey::make(machine, key.secretKey))
            .set("check", EnrolCode::check(c.secret(), machine, key.publicKey));
    }

    std::string header(const std::string& path, const std::string& body, const std::string& method = "POST")
    {
        MachineProof proof;
        proof.machine = machine;
        proof.run = run;
        proof.counter = ++counter;

        return proof.header({ method, path, body }, realm, key.secretKey);
    }
};
