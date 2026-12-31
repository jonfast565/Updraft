#include "SfxCommand.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/model/CarriedProof.h"
#include "updraft/package/Sfx.h"

#include <filesystem>
#include <iostream>

using namespace updraft;
using base::Fs;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

} // namespace

bool SfxCommand::exists(const std::string& path)
{
    std::error_code ec;

    return std::filesystem::exists(Fs::path(path), ec);
}

// Prefer the self-contained (static, silent-only) stub; fall back to the wizard stub, which needs the libraries beside
// it.
std::string SfxCommand::defaultStub()
{
    const std::string dir = base::Process::executableDir();
#ifdef _WIN32
    const std::string ext = ".exe";
#else
    const std::string ext;
#endif

    return exists(dir + "/updraft-setup-static" + ext) ? dir + "/updraft-setup-static" + ext
                                                       : dir + "/updraft-setup" + ext;
}

// Signing has to happen last (the signature must cover the appended package) and must leave the package intact.
int SfxCommand::signInPlace(const std::string& cmd, const std::string& outFile, const std::string& pkgPath)
{
    const auto before = pkg::Sfx::find(outFile);
    std::vector<std::string> argv = base::Process::splitCommand(cmd);
    bool usesFile = false;

    for (std::string& a : argv)
    {
        if (base::Text::contains(a, "{file}"))
        {
            a = base::Text::replaceAll(a, "{file}", outFile);
            usesFile = true;
        }
    }

    if (argv.empty() || !usesFile)
    {
        std::cerr << "error: --sign-cmd must name the installer with {file}\n";
        return kUsage;
    }

    const std::string program = argv.front();

    argv.erase(argv.begin());

    const auto result = base::Process::run(program, argv);
    if (!result.ok())
    {
        std::cerr << "error: the signing command failed:\n" << (result.started ? result.output : result.error) << "\n";
        return kFail;
    }

    const auto after = pkg::Sfx::find(outFile);
    if (!before || !after || before->offset != after->offset || before->size != after->size)
    {
        std::cerr
            << "error: the signing command damaged the installer (its embedded package can no longer be found); the file must not be used\n";
        return kFail;
    }

    const std::string tmp = outFile + ".check";
    const bool copied = pkg::Sfx::copyPackage(outFile, tmp).ok();
    const auto embedded = copied ? base::Sha256::file(tmp) : std::nullopt;
    const auto original = base::Sha256::file(pkgPath);
    std::error_code ec;

    std::filesystem::remove(Fs::path(tmp), ec);

    if (!embedded || embedded != original)
    {
        std::cerr << "error: the signing command altered the embedded package; the file must not be used\n";
        return kFail;
    }

    std::cout << "signed " << outFile << "\n";
    return kOk;
}

base::CommandLine SfxCommand::options()
{
    base::CommandLine line("updraftctl sfx", "A single-file installer: the setup stub with the package appended");

    line.add({ "stub", "file", "setup executable to use as the stub (default: updraft-setup next to updraftctl)", "" })
        .add({ "output", "file", "Output installer", "", { "o" } })
        .add({ "signature", "file", "package signature to embed (default: FILE.upkg.sig when it exists)", "" })
        .add(
            {
                "sign-cmd", "cmd",
                "command that code-signs the installer in place; {file} is replaced by its path (run after the package is appended)",
                ""
            })
        .positionals(0, 64, "FILE.upkg");
    return line;
}

std::optional<int> SfxCommand::readArguments(const std::vector<std::string>& args, base::CommandLine* line)
{
    std::string why;
    if (!line->parse(args, &why))
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    if (line->helpRequested())
    {
        std::cout << line->helpText();
        return kOk;
    }

    if (line->positional().size() != 1)
    {
        std::cerr << "error: expected 1 argument(s)\n";
        return kUsage;
    }

    if (!line->isSet("output"))
    {
        std::cerr << "error: sfx needs -o\n";
        return kUsage;
    }

    return std::nullopt;
}

int SfxCommand::readSignature(const base::CommandLine& line, std::string* signature)
{
    const std::string pkgPath = line.positional()[0];
    const std::string sigPath = line.isSet("signature") ? line.value("signature") : pkgPath + ".sig";
    if (exists(sigPath))
    {
        const auto content = Fs::readFile(sigPath, updraft::CarriedProof::kMaxBytes);

        if (!content)
        {
            std::cerr << "error: cannot read " << sigPath << "\n";
            return kFail;
        }

        *signature = *content;
    }
    else if (line.isSet("signature"))
    {
        std::cerr << "error: " << sigPath << " does not exist\n";
        return kFail;
    }
    else
    {
        std::cerr << "note: " << pkgPath
                  << " has no .sig; installers with a root certificate built in will refuse it\n";
    }

    return kOk;
}

int SfxCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine line = options();

    if (const auto code = readArguments(args, &line))
    {
        return *code;
    }

    const std::string stub = line.value("stub").empty() ? defaultStub() : line.value("stub");
    const std::string pkgPath = line.positional()[0];
    const std::string outFile = line.value("output");
    std::string signature;

    if (const int code = readSignature(line, &signature); code != kOk)
    {
        return code;
    }

    const auto written = pkg::Sfx::write(stub, pkgPath, outFile, signature);
    if (!written)
    {
        std::cerr << "error: " << written.error().message << "\n";
        return kFail;
    }

    if (line.isSet("sign-cmd"))
    {
        if (const int code = signInPlace(line.value("sign-cmd"), outFile, pkgPath); code != kOk)
        {
            return code;
        }
    }

    std::error_code ec;

    std::cout << "wrote " << outFile << " (" << std::filesystem::file_size(Fs::path(outFile), ec) << " bytes)\n";
    return kOk;
}
