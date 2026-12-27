// +--------------------------------------------------------------------------------------------------+
// | File:        Folder.h                                                                            |
// | Description: A temporary folder of files with the keys to collect them into a sealed bundle and  |
// |              open it again.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Fixture.h"
#include "support/Joined.h"
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/bundle/BundleMaker.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"

#include <filesystem>

using namespace updraft;

struct Folder
{
    test::TempDir dir;
    base::Crypto::KeyPair key = base::Crypto::generateKeyPair();
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    std::string root = base::Fs::utf8(std::filesystem::canonical(base::Fs::path(dir.path())));

    std::string file(const std::string& name, const std::string& data) const
    {
        REQUIRE(writeFile(root + "/" + name, data));
        return root + "/" + name;
    }

    fleet::Collect ask(std::vector<std::string> names) const { return { std::move(names) }; }

    bundle::BundleMaker::Options options(std::map<std::string, std::vector<std::string>> entries) const;

    SealedOutput::Sign sign() const
    {
        return [this](std::string_view t)
        {
            return Signature::make(DocumentKind::Output, t, machine.secretKey)->signature;
        };
    }

    std::unique_ptr<MachineIdentity> identity() const
    {
        return test::Joined::in(root + "/identity", "abcdef01", machine);
    }

    bundle::BundleReader::Bundle open(const std::string& sealed) const
    {
        return bundle::BundleReader::open(base::Crypto::toBase64(sealed), key.secretKey, "cmd-1", "abcdef01",
                                          { machine.publicKey });
    }
};
