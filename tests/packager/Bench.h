// +--------------------------------------------------------------------------------------------------+
// | File:        Bench.h                                                                             |
// | Description: A temporary folder and release key in which packager tests make files and look at   |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/MacMaker.h"
#include "support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/packager/Recognizer.h"

#include <filesystem>
#include <string>

using namespace updraft;
namespace fs = std::filesystem;

struct Bench
{
    test::TempDir dir;
    std::string root = base::Fs::utf8(fs::canonical(base::Fs::path(dir.path())));
    std::string out = root + "/out";
    std::string why;
    base::Crypto::KeyPair keys = base::Crypto::generateKeyPair();

    std::string put(const std::string& name, const std::string& bytes) const
    {
        test::writeFile(root + "/" + name, bytes);
        return root + "/" + name;
    }

    std::string keyFile() const { return put("release.key", base::Crypto::toBase64(keys.secretKey)); }

    packager::Finding look(const std::string& path)
    {
        auto currentLook = packager::Recognizer().look(path, &why);

        REQUIRE_MESSAGE(currentLook, path << ": " << why);
        return *currentLook;
    }

    std::string refusal(const std::string& path)
    {
        why.clear();
        REQUIRE(!packager::Recognizer().look(path, &why));
        return why;
    }

    // As a compiler leaves it: nobody signed it, not even the system whose program it is made from.
    static std::string unsignedApp(const std::string& folder)
    {
        const std::string app = test::MacMaker::app(folder, "Demo", "org.example.demo", "1", false);

        REQUIRE(base::Process::run("/usr/bin/codesign", { "--remove-signature", app + "/Contents/MacOS/Demo" }).ok());
        return app;
    }

    // Installs a package in a sandbox, the way an agent would run it.
    base::Process::Outcome install(const std::string& package, const std::string& name) const
    {
        return base::Process::run(UPDRAFTCTL_EXE, { "run", package, "--sandbox", root + "/" + name });
    }
};
