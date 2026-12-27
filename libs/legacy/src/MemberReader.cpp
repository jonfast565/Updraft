#include "MemberReader.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/legacy/State.h"
#include "updraft/model/MachineKey.h"

namespace updraft::legacy
{

base::Json MemberReader::write(const State::Member& m)
{
    base::Json json = base::Json()
                          .set("machine", m.machine)
                          .set("realm", m.realm)
                          .set("code", m.code)
                          .set("made", base::Time::toIso(m.made))
                          .set("counter", m.counter)
                          .set("run", m.run);

    if (!m.key.empty())
    {
        json.set("key", base::Crypto::toBase64(m.key));
    }

    if (!m.before.empty())
    {
        json.set("before", base::Crypto::toBase64(m.before));
    }

    if (!m.next.empty())
    {
        json.set("next", base::Crypto::toBase64(m.next));
    }

    return json;
}

State::Member MemberReader::read(const base::Json& o)
{
    const auto secret = [&o](const char* name)
    {
        return base::Crypto::fromBase64(o[name].asString(), base::Crypto::kSecretKeyBytes).value_or("");
    };

    const auto made = base::Time::parseIso(o["made"].asString());

    if (!made || !MachineKey::validId(o["machine"].asString()) || !o["counter"].integer())
    {
        return {};
    }

    return
    {
        o["machine"].asString(), o["realm"].asString(), secret("key"), secret("next"), o["code"].asString(), *made,
        *o["counter"].integer(), secret("before"), o["run"].asString()
    };
}

} // namespace updraft::legacy
