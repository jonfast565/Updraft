#include "PublishCommands.h"

#include "ExternalCommand.h"
#include "GitHub.h"
#include "PolicyEdit.h"
#include "ReleaseUpload.h"
#include "SignedFile.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/github/Release.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/RootChain.h"
#include "updraft/package/Delta.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/publish/AutoDelta.h"
#include "updraft/publish/ManifestBuilder.h"
#include "updraft/publish/ManifestInput.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>

using namespace updraft;
using base::CommandLine;
using base::Fs;
using Option = CommandLine::Option;

namespace
{

const Option kKey
{
    "key",
    "file",
    "Ed25519 secret key file (or UPDRAFT_APPROVAL_KEY, or the saved one: updraftctl key)",
    ""
};

const Option kToken
{
    "token-file",
    "file",
    "File with a GitHub token, - = standard input (default: $GITHUB_TOKEN, then the one saved with `updraftctl key github`)",
    ""
};

const Option kApi
{
    "api",
    "url",
    "GitHub API base URL (GitHub Enterprise: https://host/api/v3)",
    ""
};

const Option kRepo
{
    "repo",
    "owner/repo",
    "owner/repo",
    ""
};

}

CommandLine PublishCommands::releaseOptions()
{
    CommandLine line("updraftctl release create", "Build, approve and publish a release");

    line.add(kRepo)
        .add(kKey)
        .add(kToken)
        .add(kApi)
        .add({ "tag", "tag", "Release tag (default: v<version>)", "" })
        .add({ "title", "text", "Release title", "" })
        .add({ "notes-file", "file", "Markdown release notes", "" })
        .add({ "prerelease", "", "Mark as a prerelease", "" })
        .add({ "min-agent", "semver", "Minimum agent version", "" })
        .add({ "upgrade-from", "range", "Version range allowed to upgrade, e.g. >=1.0.0", "" })
        .add(
        {
            "allow-downgrade", "",
            "Allow installing this version manually over a newer one (policy recalls never need it)", ""
        })
        .add(
            {
                "no-undo", "",
                "Machines that update to this version may not go back to the one they had before without that version's --allow-downgrade (use when it changes data one way)",
                ""
            })
        .add({ "requires-reboot", "", "Mark artifacts as requiring a reboot", "" })
        .add({ "released", "time", "ISO-8601 release time (for reproducible output)", "" })
        .add({ "product", "name", "Product name (needed when the release has only vendor installers)", "" })
        .add({ "version", "x.y.z", "Version (same)", "" })
        .add(
        {
            "external",
            "file",
            "SPEC.json from `updraftctl external add`: publish a vendor installer (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "delta",
            "spec",
            "FROMVERSION=FILE.udelta: upgrade shortcut from an older version (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "delta-from",
            "file",
            "OLD.upkg: build the upgrade shortcut from this older package and attach it (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "windows-installer",
            "spec",
            "PLATFORM=FILE.msi: the same product for agents that Windows Installer installed (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "linux-installer",
            "spec",
            "PLATFORM=FILE.deb: the same product for agents that dpkg installed (repeatable)",
            "",
            {},
            true
        })
        .add({ "delta-last", "n", "The same for the last N releases in the --to folder", "" })
        .add({ "out-dir", "dir", "Instead of uploading, write manifest.json(+.sig) here", "" })
        .add(
        {
            "shared", "",
            "The release holds other products, too: call the manifest PRODUCT.manifest.json (GitHub and --out-dir)", ""
        })
        .add(
            {
                "to", "target",
                "Publish to a static host folder instead of GitHub: dir:PATH (then copy PATH to your HTTPS server or bucket), or to a fleet server: server:URL",
                ""
            })
        .positionals(1, 64, "create PKG...");
    TrustOption::add(&line);
    return line;
}

// The deltas --delta-from and --delta-last ask for: built into `dir`, added to `in`, and what they save printed. An
// exit code.
int PublishCommands::buildDeltas(const CommandLine& p, const std::string& dir, publish::ManifestInput* in)
{
    std::vector<std::string> older = p.values("delta-from");

    std::string why;
    if (p.isSet("delta-last"))
    {
        std::int64_t count = 0;

        if (!base::Text::toInt64(p.value("delta-last"), &count) || count < 1 || count > 20)
        {
            return ReleaseUpload::usage("--delta-last takes a number from 1 to 20");
        }

        const std::string to = p.value("to");

        if (to.rfind("dir:", 0) != 0)
        {
            return ReleaseUpload::usage(
                "--delta-last needs --to dir:PATH; elsewhere name the old packages with --delta-from");
        }

        const auto last = publish::AutoDelta::lastReleases(to.substr(4), in->packages, int(count), &why);

        if (!why.empty())
        {
            return ReleaseUpload::fail(why);
        }

        if (last.empty())
        {
            std::cout << "no earlier release in " << to.substr(4) << ": no deltas\n";
        }

        older.insert(older.end(), last.begin(), last.end());
    }

    if (older.empty())
    {
        return GitHub::kOk;
    }

    if (dir.empty())
    {
        return ReleaseUpload::fail("cannot make a temporary folder");
    }

    std::cout << "building deltas…\n" << std::flush;

    const auto out = publish::AutoDelta::make(older, in->packages, dir);

    if (!out.error.empty())
    {
        return ReleaseUpload::fail(out.error);
    }

    for (const auto& m : out.made)
    {
        in->deltas.push_back({ m.from, m.path });
        std::cout << "  from " << m.from << " for " << m.platform << ": " << base::Text::bytesIec(double(m.size))
                  << " instead of " << base::Text::bytesIec(double(m.fullSize)) << "\n";
    }

    for (const std::string& line : out.skipped)
    {
        std::cout << "  no delta from " << line << "\n";
    }

    return GitHub::kOk;
}

CommandLine PublishCommands::policyOptions()
{
    CommandLine line("updraftctl policy", "Edit, approve and publish channels.json");

    line.add({ "file", "file", "Local policy file (default mode; writes FILE and FILE.sig)", "" })
        .add(kRepo)
        .add(kKey)
        .add(kToken)
        .add(kApi)
        .add(
            {
                "server", "url",
                "The policy this fleet server hands out: it approves and publishes, for an admin who is signed in (updraftctl fleet login)",
                ""
            })
        .add({ "path", "path", "Policy path in the repo", "" })
        .add({ "ref", "branch", "Branch", "" })
        .add({ "push", "", "Write the approved policy back to --repo (contents API)", "" })
        .add({ "channel", "name", "Channel (default: stable)", "" })
        .add({ "rollout", "pct", "Rollout percent 0..100", "" })
        .add({ "to", "version", "Fallback version for `recall`", "" })
        .add(
            {
                "yes", "",
                "don't ask: recall with --server, before machines may go back; approve-again, when the policy does not verify and you have looked through it",
                ""
            })
        .add({ "for-days", "n", "step-back: how long machines may still go back, 1 to 90 days (default 90)", "" })
        .add({ "platform", "id", "Platform id for `override`", "" })
        .add({ "message", "text", "Commit message for --push", "" })
        .add(
            {
                "install-at", "time",
                "promote/schedule: not before this date and time (2026-12-20T02:00 = each machine's local time; add Z or +01:00 for one moment everywhere); machines download at once",
                ""
            })
        .add(
            {
                "predownload", "on|off",
                "promote: machines outside the rollout download the target too and hold it (--predownload=off turns it off)",
                ""
            })
        .add(
        {
            "force-after", "hours", "promote: hours after which a held release installs without approval (-1 = never)",
            ""
        })
        .add({ "group", "name", "schedule/clear-schedule: the host group", "" })
        .add({ "days", "list", "schedule: weekly slot days, e.g. sat,sun (default: every day)", "" })
        .add({ "at", "time", "schedule: weekly slot start HH:mm", "" })
        .add({ "duration", "min", "schedule: weekly slot length in minutes (default 120)", "" })
        .add(
        {
            "fleet-server", "url",
            "promote/rollout: check the fleet server first and warn when the newest version fails too often", ""
        })
        .add(
        {
            "max-failure-rate", "rate",
            "With --fleet-server: the failure rate that triggers the warning (default 0.05)", ""
        })
        .positionals(
            1, 6,
            "show|promote|rollout|recall|unrecall|pin|unpin|override|clear-override|next|schedule|clear-schedule PRODUCT [VERSION|KEY]... | step-back PRODUCT FROM TO | expire DAYS|never | renew | approve-again");
    TrustOption::add(&line);
    return line;
}

// Whether machines would take a release signed with this key. A build system that knows no root can still sign: the
// machines decide.
int PublishCommands::releaseSigner(const CommandLine& p, const std::string& key)
{
    if (!TrustOption::given(p))
    {
        std::cerr << "note: not checked whether this key may approve releases (--root FILE does that)\n";
        return GitHub::kOk;
    }

    std::string why;
    const std::string to = p.value("to");
    const std::string folder = to.starts_with("dir:") ? to.substr(4) : std::string();
    const auto trust = TrustOption::find(
        p, folder.empty() ? TrustOption::Fetch() : TrustOption::beside(folder + "/channels.json"), &why);

    if (!trust)
    {
        return ReleaseUpload::fail(why);
    }

    why = trust->approvalProblem(Right::kRelease, keys::ApprovalKey::publicKeyOf(key), base::Time::now());
    return why.empty() ? GitHub::kOk
                       : ReleaseUpload::fail("machines would refuse a release approved with this key: " + why);
}

int PublishCommands::readInput(const CommandLine& line, const std::vector<std::string>& packages,
                               publish::ManifestInput* in)
{
    in->packages = packages;
    in->product = line.value("product");
    in->version = line.value("version");

    std::string why;
    const auto externals = ExternalCommand::load(line.values("external"), &why);

    if (!externals)
    {
        return ReleaseUpload::fail(why);
    }

    in->externals = *externals;

    if (line.isSet("notes-file"))
    {
        const auto notes = PolicyEdit::read(line.value("notes-file"));

        if (!notes)
        {
            return ReleaseUpload::fail("cannot read " + line.value("notes-file"));
        }

        in->notesMarkdown = *notes;
    }

    in->minAgent = line.value("min-agent");
    in->upgradeFrom = line.value("upgrade-from");
    in->downgradeAllowed = line.isSet("allow-downgrade");
    in->undoAllowed = !line.isSet("no-undo");
    in->requiresReboot = line.isSet("requires-reboot");
    in->released = line.value("released");

    for (const std::string& spec : line.values("windows-installer"))
    {
        const std::size_t eq = spec.find('=');

        if (eq == 0 || eq == std::string::npos)
        {
            return ReleaseUpload::usage("--windows-installer expects PLATFORM=FILE.msi");
        }

        in->windowsInstallers.push_back({ spec.substr(0, eq), spec.substr(eq + 1) });
    }

    for (const std::string& spec : line.values("linux-installer"))
    {
        const std::size_t eq = spec.find('=');

        if (eq == 0 || eq == std::string::npos)
        {
            return ReleaseUpload::usage("--linux-installer expects PLATFORM=FILE.deb");
        }

        in->linuxInstallers.push_back({ spec.substr(0, eq), spec.substr(eq + 1) });
    }

    for (const std::string& spec : line.values("delta"))
    {
        const std::size_t eq = spec.find('=');

        if (eq == 0 || eq == std::string::npos)
        {
            return ReleaseUpload::usage("--delta expects FROMVERSION=FILE.udelta");
        }

        in->deltas.push_back({ spec.substr(0, eq), spec.substr(eq + 1) });
    }

    return GitHub::kOk;
}

std::vector<std::string> PublishCommands::filesOf(const publish::ManifestInput& in)
{
    std::vector<std::string> files = in.packages;

    for (const auto& external : in.externals)
    {
        if (!external.file.empty())
        {
            files.push_back(external.file);
        }
    }

    for (const auto& installer : in.windowsInstallers)
    {
        files.push_back(installer.second);
    }

    for (const auto& installer : in.linuxInstallers)
    {
        files.push_back(installer.second);
    }

    for (const auto& delta : in.deltas)
    {
        files.push_back(delta.second);
    }

    return files;
}

int PublishCommands::release(const std::vector<std::string>& args)
{
    if (args.empty() || args[0] != "create")
    {
        std::cerr
            << "usage: updraftctl release create (--repo O/R | --to dir:PATH | --to server:URL) [--tag vX.Y.Z] --key FILE PKG.upkg...\n";
        return GitHub::kUsage;
    }

    CommandLine line = releaseOptions();

    int code = GitHub::kOk;
    if (!GitHub::parse(line, args, &code))
    {
        return code;
    }

    const auto key = PolicyEdit::secretKey(line);

    if (!key)
    {
        return GitHub::kUsage;
    }

    if (const int bad = releaseSigner(line, *key); bad != GitHub::kOk)
    {
        return bad;
    }

    const std::vector<std::string> pos(line.positional().begin() + 1, line.positional().end());

    if (pos.empty() && !line.isSet("external"))
    {
        return ReleaseUpload::usage("give at least one package or --external SPEC.json");
    }

    publish::ManifestInput in;

    if (const int bad = readInput(line, pos, &in); bad != GitHub::kOk)
    {
        return bad;
    }

    if (line.isSet("out-dir") && (line.isSet("delta-from") || line.isSet("delta-last")))
    {
        return ReleaseUpload::usage(
            "--out-dir writes only the manifest: make the deltas with `updraftctl delta` and attach them with --delta");
    }

    if (line.isSet("shared") && line.isSet("to"))
    {
        return ReleaseUpload::usage("--shared is for GitHub: folders and fleet servers keep products apart already");
    }

    const base::ScratchDir scratch; // holds built deltas until they are uploaded
    if (const int bad = buildDeltas(line, scratch.path(), &in); bad != GitHub::kOk)
    {
        return bad;
    }

    auto built = publish::ManifestBuilder::build(in, *key);

    if (!built)
    {
        return ReleaseUpload::fail(built.error().message);
    }

    const ReleaseUpload release(line, std::move(*built), filesOf(in));

    if (line.isSet("out-dir"))
    {
        return release.toFolder();
    }

    if (line.isSet("to"))
    {
        return release.toStaticHost(*key);
    }

    return release.toGitHub(in.notesMarkdown);
}

int PublishCommands::approvePackage(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl approve-package",
                     "Approve a package for installers that know your fleet's root certificate");

    TrustOption::add(&line);
    line.add(kKey)
        .add({ "output", "file", "Signature file (default: PACKAGE.sig)", "", { "o" } })
        .positionals(1, 1, "PACKAGE.upkg");

    int code = GitHub::kOk;
    if (!GitHub::parse(line, args, &code))
    {
        return code;
    }

    const auto key = PolicyEdit::secretKey(line);

    if (!key)
    {
        return GitHub::kUsage;
    }

    const std::string pkgPath = line.positional()[0];
    std::int64_t size = 0;
    const auto digest = base::Sha256::file(pkgPath, &size);

    if (!digest)
    {
        return ReleaseUpload::fail("cannot read " + pkgPath);
    }

    std::string why;
    TrustOption::Files trust;
    const auto fleet = TrustOption::fleet(line, TrustOption::Fetch(), &why, &trust);

    if (!fleet)
    {
        return ReleaseUpload::fail(why);
    }

    // An installer checks it alone, from the root it was built with: so does this.
    const std::string hash = base::Crypto::toHex(*digest);
    const std::string sig = pkg::PackageSignature::sign(hash, size, *key, { trust.json, trust.signature, trust.roots });

    why = sig.empty() ? "the key is not an approval key"
                      : pkg::PackageSignature::verify(sig, hash, size, fleet->roots().front().key());

    if (!why.empty())
    {
        return ReleaseUpload::fail("installers would refuse this signature: " + why);
    }

    const std::string outPath = line.isSet("output") ? line.value("output") : pkgPath + ".sig";

    if (!ReleaseUpload::write(outPath, sig, &why))
    {
        return ReleaseUpload::fail("cannot write " + outPath + " " + why);
    }

    std::cout << "wrote " << outPath << " (installers with your root certificate accept " << pkgPath
              << " only together with it;\n"
              << "updraftctl sfx embeds it automatically)\n";
    return GitHub::kOk;
}

int PublishCommands::delta(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl delta", "An upgrade shortcut from one package to the next");

    line.add({ "output", "file", "Output .udelta file", "", { "o" } })
        .add({ "level", "n", "zstd level (default 19)", "" })
        .positionals(2, 2, "OLD.upkg NEW.upkg");

    int code = GitHub::kOk;
    if (!GitHub::parse(line, args, &code))
    {
        return code;
    }

    if (!line.isSet("output"))
    {
        return ReleaseUpload::usage("delta needs -o");
    }

    const auto& pos = line.positional();
    const std::string output = line.value("output");

    const auto delta =
        pkg::Delta::make(pos[0], pos[1], output, line.isSet("level") ? std::atoi(line.value("level").c_str()) : 19);
    if (!delta)
    {
        return ReleaseUpload::fail(delta.error().message);
    }

    std::error_code ec;

    std::cout << "wrote " << output << " (" << std::filesystem::file_size(Fs::path(output), ec)
              << " bytes; the full package is " << std::filesystem::file_size(Fs::path(pos[1]), ec) << ")\n"
              << "attach it with: updraftctl release create ... --delta <old version>=" << output << " " << pos[1]
              << "\n";
    return GitHub::kOk;
}

int PublishCommands::policy(const std::vector<std::string>& args)
{
    CommandLine line = policyOptions();

    int code = GitHub::kOk;
    if (!GitHub::parse(line, args, &code))
    {
        return code;
    }

    return PolicyEdit(line).run();
}

std::string PublishCommands::readManifest(const std::string& text, std::string* said)
{
    std::string why;
    const auto manifest = Manifest::fromJson(text, &why);

    if (manifest)
    {
        *said = "manifest for " + manifest->product + " " + manifest->version.toString() + ", " +
                std::to_string(manifest->artifacts.size()) + " artifact(s), signature valid";
    }

    return manifest ? std::string() : why;
}

std::string PublishCommands::readPolicy(const std::string& text, std::string* said)
{
    std::string why;
    const auto policy = Policy::fromJson(text, &why);

    if (!policy)
    {
        return why;
    }

    *said = "policy serial " + std::to_string(policy->serial) + ", " + std::to_string(policy->products.size()) +
            " product(s), signature valid";

    if (!policy->expires)
    {
        return {};
    }

    if (policy->expired(base::Time::now()))
    {
        return "it EXPIRED at " + base::Time::toIso(*policy->expires);
    }

    *said += ", valid until " + base::Time::toIso(*policy->expires);
    return {};
}

std::string PublishCommands::readCatalog(const std::string& text, std::string* said)
{
    std::string why;
    const auto catalog = Catalog::parse(text, &why);

    if (!catalog)
    {
        return why;
    }

    if (catalog->expired(base::Time::now()))
    {
        return "it EXPIRED at " + base::Time::toIso(*catalog->expires);
    }

    *said = "catalogue serial " + std::to_string(catalog->serial) + ", " + std::to_string(catalog->packages.size()) +
            " package(s), signature valid" +
            (catalog->expires ? ", valid until " + base::Time::toIso(*catalog->expires) : "");

    return {};
}

std::optional<SignedFile> PublishCommands::kindOf(const std::string& text)
{
    const base::Json parsed = base::Json::parse(text).value_or(base::Json());

    if (parsed.contains("artifacts"))
    {
        return SignedFile
        {
            DocumentKind::Release,
            Right::kRelease,
            readManifest
        };
    }

    if (parsed["packages"].isArray())
    {
        return SignedFile
        {
            DocumentKind::Catalog,
            Right::kSoftware,
            readCatalog
        }; // a policy's are an object
    }

    if (parsed.contains("products"))
    {
        return SignedFile
        {
            DocumentKind::Policy,
            Right::kPolicy,
            readPolicy
        };
    }

    return std::nullopt;
}

int PublishCommands::failed(const std::string& why)
{
    std::cerr << "FAILED: " << why << "\n";
    return ReleaseUpload::kFail;
}

int PublishCommands::verifyTrust(const CommandLine& line, const std::string& doc, const std::string& signature)
{
    const std::string path = line.positional()[0];

    const auto from = [&](std::string*)
    {
        return std::optional(TrustOption::Files
        {
            doc,
            signature,
            base::Fs::readFile(RootChain::beside(path), RootChain::kMaxBytes).value_or(std::string())
        });
    };

    std::string why;
    const auto found = TrustOption::find(line, from, &why);

    if (!found)
    {
        return failed(why);
    }

    if (found->json() != doc)
    {
        return failed("a newer trust file is known here: serial " + std::to_string(found->serial()));
    }

    std::cout << "OK: trust file serial " << found->serial() << ", " << found->file()->accounts.size()
              << " account(s), approved by the root\n";
    return GitHub::kOk;
}

int PublishCommands::verify(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl verify",
                     "Check an approved manifest, policy, catalogue or trust file as a machine does");

    line.add({ "sig", "file", "Signature file (default: FILE.sig)", "" }).positionals(1, 1, "FILE");
    TrustOption::add(&line);

    int code = GitHub::kOk;
    if (!GitHub::parse(line, args, &code))
    {
        return code;
    }

    const std::string path = line.positional()[0];
    const auto doc = PolicyEdit::read(path);

    if (!doc)
    {
        return ReleaseUpload::fail("cannot read " + path);
    }

    const std::string signature =
        PolicyEdit::read(line.isSet("sig") ? line.value("sig") : path + ".sig").value_or(std::string());

    if (base::Json::parse(*doc).value_or(base::Json()).contains("accounts"))
    {
        return verifyTrust(line, *doc, signature);
    }

    std::string why;
    std::string said;
    const auto kind = kindOf(*doc);

    if (!kind)
    {
        return failed("it is neither a manifest, a policy, a catalogue nor a trust file");
    }

    const auto trust = TrustOption::find(line, TrustOption::beside(path), &why);

    if (!trust)
    {
        return ReleaseUpload::fail(why);
    }

    if (const std::string bad = trust->vouched(kind->kind, kind->right, *doc, signature, base::Time::now());
        !bad.empty())
    {
        return failed(bad);
    }

    if (why = kind->read(*doc, &said); !why.empty())
    {
        return failed("the signature is good, but " + why);
    }

    std::cout << "OK: " << said << "\n";
    return GitHub::kOk;
}
