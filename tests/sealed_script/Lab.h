// +--------------------------------------------------------------------------------------------------+
// | File:        Lab.h                                                                               |
// | Description: Two machines and the keys of three people, to seal scripts for and try who can open |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Machine.h"
#include "support/SealedScripts.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/Recipients.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <cstdio>

using namespace updraft;
using namespace updraft::sealed_script;

struct Lab
{
    using Standing = certs::EnrolledMachine::Standing;
    static inline const std::string kSecret = "echo the-secret-word";

    Machine a
    {
        "aaaa000011112222"
    };
    Machine b
    {
        "bbbb000011112222"
    };
    base::Crypto::KeyPair me = base::Crypto::generateKeyPair();
    base::Crypto::KeyPair second = base::Crypto::generateKeyPair();
    base::Crypto::KeyPair stranger = base::Crypto::generateKeyPair();
    std::map<std::string, std::vector<std::string>> vouched; // machine -> its keys

    base::Json machines() const
    {
        base::Json array = base::Json::Array{};

        array.push(a.entry({ "web" }));
        array.push(b.entry());
        return array;
    }

    std::vector<certs::EnrolledMachine> enrolled() const { return { a.joined(), b.joined(Standing::Fits) }; }

    fleet::Command plain() const;

    fleet::CommandTarget all() const
    {
        fleet::CommandTarget target;
        target.all = true;

        return target;
    }

    std::vector<ScriptSealer::Machine> to() const { return Recipients::of(machines(), all(), enrolled()).keys(); }

    fleet::Command sealed(const std::vector<std::string>& people = {}) const
    {
        return test::SealedScripts::of(plain(), to(), me.secretKey, people);
    }

    PageReader reader(bool withKey = true);

    void vouch() { vouched = { { a.id, { a.key.publicKey } }, { b.id, { b.key.publicKey } } }; }

    base::Json chunk(const Machine& from, std::int64_t seq, const std::string& stream, const std::string& text,
                     const std::string& command = "cmd-1") const;
};
