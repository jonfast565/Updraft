#pragma once
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/model/KeyChain.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/publish/KeySteps.h"

#include <string>
#include <vector>

namespace updraft::test {

// Throwaway keys that follow one another, and the keys.json that says so.
struct KeyLine {
    std::vector<base::Crypto::KeyPair> keys;
    KeyChain chain;

    explicit KeyLine(int n, int first = 0) : keys(make(n)), chain(keys[std::size_t(first)].publicKey) {}
    static std::vector<base::Crypto::KeyPair> make(int n)
    {
        std::vector<base::Crypto::KeyPair> out;
        for (int i = 0; i < n; ++i) out.push_back(base::Crypto::generateKeyPair());
        return out;
    }
    const std::string &pub(int i) const { return keys[std::size_t(i)].publicKey; }
    const std::string &secret(int i) const { return keys[std::size_t(i)].secretKey; }
    std::string text(int i) const { return base::Crypto::toBase64(pub(i)); }
    std::string sign(const std::string &document, int i) const { return SignedDocument::sign(document, secret(i)); }

    void add(int signer, int next) { take(publish::KeySteps::add(chain, secret(signer), secret(next))); }
    void retire(int signer, int key, const std::vector<std::string> &manifests = {}) { take(publish::KeySteps::retire(chain, secret(signer), pub(key), manifests)); }
    std::string file() const
    {
        KeyFile f;
        REQUIRE(f.put(chain).empty());
        return f.dump();
    }

private:
    void take(base::Result<KeyChain> next)
    {
        REQUIRE_MESSAGE(next.ok(), (next.ok() ? std::string() : next.error().message));
        chain = *next;
    }
};

} // namespace updraft::test
