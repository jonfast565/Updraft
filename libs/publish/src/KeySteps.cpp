#include "updraft/publish/KeySteps.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandSigner.h"

namespace updraft::publish {

base::Result<KeyChain> KeySteps::sign(KeyChain chain, std::string payload, const std::vector<std::string_view> &secrets)
{
    KeyChain::Step s{std::move(payload), {}};
    for (const std::string_view secret : secrets) s.signatures.push_back({fleet::CommandSigner::publicKeyOf(secret), base::Crypto::sign(s.payload, secret)});
    const std::string bad = chain.append(std::move(s));   // the check machines make
    return bad.empty() ? base::Result<KeyChain>(std::move(chain)) : base::Result<KeyChain>(base::Error{base::Error::Kind::Signature, bad});
}

base::Result<KeyChain> KeySteps::add(KeyChain chain, std::string_view signer, std::string_view next)
{
    std::string payload = chain.payload(KeyChain::Action::Add, fleet::CommandSigner::publicKeyOf(next));
    return sign(std::move(chain), std::move(payload), {signer, next});
}

base::Result<KeyChain> KeySteps::retire(KeyChain chain, std::string_view signer, std::string_view key, const std::vector<std::string> &manifests)
{
    std::string payload = chain.payload(KeyChain::Action::Retire, key, manifests);
    return sign(std::move(chain), std::move(payload), {signer});
}

} // namespace updraft::publish
