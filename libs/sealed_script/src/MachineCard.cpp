#include "updraft/sealed_script/MachineCard.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/SealedScript.h"
#include "updraft/sealed/SealedBox.h"

namespace updraft::sealed_script {

using base::Crypto;
using base::Json;

std::string MachineCard::statement(const std::string &machine, const std::string &box) { return "updraft-machine-box-v1\n" + machine + "\n" + box; }

MachineCard MachineCard::of(const fleet::MachineKey &key, const std::string &machine)
{
    const auto keys = sealed::SealedBox::keysFor(key.secretKey());
    if (!keys) return {};
    return {key.publicKey(), keys->publicKey, key.sign(statement(machine, keys->publicKey))};
}

std::optional<MachineCard> MachineCard::read(const Json &o, const std::string &machine)
{
    if (!o["identity"].isString() || !o["box"].isString() || !o["signature"].isString()) return std::nullopt;
    const auto identity = Crypto::fromBase64(o["identity"].asString(), Crypto::kPublicKeyBytes);
    const auto box = Crypto::fromBase64(o["box"].asString(), fleet::SealedScript::kKeyBytes);
    const auto signature = Crypto::fromBase64(o["signature"].asString(), Crypto::kSignatureBytes);
    if (!identity || !box || !signature || !Crypto::verify(statement(machine, *box), *signature, *identity)) return std::nullopt;
    return MachineCard{*identity, *box, *signature};
}

Json MachineCard::toJson() const
{
    return Json().set("identity", Crypto::toBase64(identity)).set("box", Crypto::toBase64(box)).set("signature", Crypto::toBase64(signature));
}

} // namespace updraft::sealed_script
