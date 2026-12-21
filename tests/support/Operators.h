#pragma once
// Throwaway operator keys and the command_keys / require_cosign lists made from them, for the suites that sign commands.
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandSigner.h"

#include <chrono>
#include <string>
#include <vector>

namespace updraft::test {

struct Operator {
    base::Crypto::KeyPair pair = base::Crypto::generateKeyPair();
    std::string label;
    std::vector<std::string> actions;

    Operator(std::string l, std::vector<std::string> a) : label(std::move(l)), actions(std::move(a)) {}
    std::string fingerprint() const { return fleet::KeyFingerprint::of(pair.publicKey); }
    std::string publicBase64() const { return base::Crypto::toBase64(pair.publicKey); }
    base::Json entry() const
    {
        base::Json list = base::Json::Array{};
        for (const std::string &a : actions) list.push(a);
        base::Json o;
        o.set("key", publicBase64()).set("actions", std::move(list));
        if (!label.empty()) o.set("label", label);
        return o;
    }
};

class Operators {
public:
    static base::Json config(const std::vector<const Operator *> &people, const std::vector<std::string> &cosign = {})
    {
        base::Json keys = base::Json::Array{}, both = base::Json::Array{};
        for (const Operator *p : people) keys.push(p->entry());
        for (const std::string &a : cosign) both.push(a);
        base::Json o;
        return o.set("command_keys", std::move(keys)).set("require_cosign", std::move(both));
    }
    static fleet::CommandKeys keys(const std::vector<const Operator *> &people, const std::vector<std::string> &cosign = {})
    {
        return fleet::CommandKeys::read(config(people, cosign), nullptr).value_or(fleet::CommandKeys{});
    }
    // The envelope with these signatures, each by `by` over the payload, in this order.
    static std::string envelope(fleet::Command c, const std::vector<const Operator *> &by)
    {
        c.cosign = true;
        return envelopeOf(fleet::CommandCodec::encode(c), by);
    }
    static std::string envelopeOf(const std::string &payload, const std::vector<const Operator *> &by)
    {
        fleet::CommandEnvelope e;
        e.cosigned = true;
        e.payload = payload;
        for (const Operator *o : by) e.signatures.push_back(*fleet::CommandSigner::signPayload(payload, o->pair.secretKey));
        return e.dump();
    }
    // An envelope rewritten to the one-signature form with the signature at `i`: what stripping amounts to.
    static std::string stripped(const std::string &envelope, std::size_t i = 0)
    {
        auto e = *fleet::CommandEnvelope::parse(envelope);
        const std::string sig = e.signatures[i].signature;
        e.cosigned = false;
        e.signatures = {{{}, sig}};
        return e.dump();
    }
    static fleet::Command script(std::int64_t serial, const std::string &machine, const std::string &body = "echo hi\n", const std::string &interpreter = "sh")
    {
        fleet::Command c;
        c.id = "cmd-" + std::to_string(serial);
        c.serial = serial;
        c.issued = base::Time::now() - std::chrono::seconds(30);
        c.expires = c.issued + std::chrono::hours(1);
        c.action = fleet::CommandAction::RunScript;
        c.script.interpreter = interpreter;
        c.script.body = body;
        c.machines = {machine};
        return c;
    }
};

} // namespace updraft::test
