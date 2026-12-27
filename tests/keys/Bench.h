// +--------------------------------------------------------------------------------------------------+
// | File:        Bench.h                                                                             |
// | Description: A key ring on a test store and a temporary file, with two keys to put into it.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Store.h"
#include "support/TempDir.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRing.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace updraft;

struct Bench
{
    test::TempDir dir;
    std::shared_ptr<Store> store = std::make_shared<Store>();
    std::string file = dir.filePath("kept/keys.json");
    std::string why;
    std::string a = base::Crypto::generateKeyPair().secretKey;
    std::string b = base::Crypto::generateKeyPair().secretKey;

    std::unique_ptr<keys::KeyRing> ring() const
    {
        return std::make_unique<keys::KeyRing>(store, file);
    } // as another run of a program sees it

    static std::string pub(const std::string& key) { return keys::ApprovalKey::publicKeyOf(key); }

    static std::string entry(const std::string& key) { return "signing key " + base::Crypto::toBase64(pub(key)); }

    std::string put(const std::string& name, const std::string& text) const
    {
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath(name), text));
        return dir.filePath(name);
    }
};
