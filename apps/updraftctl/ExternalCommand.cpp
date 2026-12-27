#include "ExternalCommand.h"

#include "HttpSync.h"
#include "Measured.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/packager/InstallerSniffer.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace updraft;
using base::Json;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
constexpr std::int64_t kMaxDownload = 8LL << 30;

}

std::string ExternalCommand::absolute(const std::string& path)
{
    std::error_code ec;
    return base::Fs::utf8(std::filesystem::absolute(base::Fs::path(path), ec).lexically_normal());
}

// One pass over a download: size and hash, nothing kept on disk.
std::optional<Measured> ExternalCommand::measureUrl(const std::string& url, std::string* why)
{
    base::Sha256 hash;
    std::int64_t size = 0;
    std::int64_t total = -1;
    bool tooBig = false;
    io::HttpRequest req;
    req.url = url;
    HttpSync::Options options;
    options.followRedirects = true; // vendor links usually redirect to a CDN; never to plain http
    options.onHead = [&](const io::HttpResponse& r)
    {
        const std::string trimmed = base::Text::trimmed(r.header("Content-Length"));
        total = !trimmed.empty() && trimmed.find_first_not_of("0123456789") == std::string::npos
                    ? std::atoll(trimmed.c_str())
                    : -1;
    };

    options.onChunk = [&](std::string_view b)
    {
        size += std::int64_t(b.size());
        hash.add(b);
        std::cerr << "\r  " << (size >> 20) << " MiB"
                  << (total > 0 ? " of " + std::to_string(total >> 20) + " MiB" : "") << "   " << std::flush;
        tooBig = size > kMaxDownload;
        return !tooBig;
    };

    const HttpSync::Reply reply = HttpSync::run(std::move(req), options);
    std::cerr << "\n";

    if (tooBig)
    {
        *why = "the download is larger than 8 GiB";
        return std::nullopt;
    }

    if (!reply.error.empty())
    {
        *why = reply.error;
        return std::nullopt;
    }

    if (reply.status != 200)
    {
        *why = "HTTP " + std::to_string(reply.status);
        return std::nullopt;
    }

    return Measured
    {
        base::Crypto::toHex(hash.finish()),
        size
    };
}

std::optional<Json> ExternalCommand::codes(const std::vector<std::string>& values, std::string* why)
{
    Json out = Json::Array();

    for (const std::string& v : values)
    {
        const bool digits = !v.empty() && v.size() <= 5 && v.find_first_not_of("0123456789") == std::string::npos;
        const int c = digits ? std::atoi(v.c_str()) : -1;

        if (c < 0 || c > 65535)
        {
            *why = "'" + v + "' is not an exit code";
            return std::nullopt;
        }

        out.push(c);
    }

    return out;
}

Json ExternalCommand::strings(const std::vector<std::string>& values)
{
    Json array = Json::Array();

    for (const std::string& v : values)
    {
        array.push(v);
    }

    return array;
}

base::CommandLine ExternalCommand::options()
{
    base::CommandLine line("updraftctl external", "Vendor installers as release artifacts");
    line.add({ "url", "url", "Pinned vendor download (https); the file is measured once, not stored", "" })
        .add({ "sha256", "hex", "With --url: the SHA-256 you already know (otherwise it is measured)", "" })
        .add({ "size", "n", "With --url: the size in bytes", "" })
        .add({ "platform", "id", "Platform id, e.g. windows-x64, macos-arm64 (required)", "" })
        .add({ "type", "type", "auto (default), msi, nsis, inno, pkg, dmg, qtifw or custom", "" })
        .add(
        {
            "arg",
            "arg",
            "Replace the type's default arguments; repeat for each ({file} and {root} are filled in)",
            "",
            {},
            true
        })
        .add({ "success-code", "n", "Exit code that means success (repeatable; default 0)", "", {}, true })
        .add({ "reboot-code", "n", "Exit code that means restart needed (repeatable)", "", {}, true })
        .add({ "timeout-min", "n", "Give up after this many minutes (default 60)", "" })
        .add({ "root", "path", "Where {root} points", "" })
        .add({ "attended", "", "The user runs it (installers that sign in or ask questions)", "" })
        .add(
        {
            "uninstall", "", "Rollback support: msi is removed with msiexec /x; other types need --uninstall-program",
            ""
        })
        .add({ "uninstall-program", "path", "Absolute path of the vendor's uninstaller ({root} is filled in)", "" })
        .add({ "uninstall-arg", "arg", "Its arguments (repeatable)", "", {}, true })
        .add(
        {
            "signer-subject", "text",
            "Certificate name the file must be signed with, exactly: its common name or whole subject (Windows)", ""
        })
        .add({ "signer-team", "id", "Apple team id the file must carry (macOS)", "" })
        .add({ "license-name", "name", "Licence the installer asks the user to accept", "" })
        .add({ "license-url", "url", "https address of its text", "" })
        .add({ "license-sha256", "hex", "SHA-256 of that text", "" })
        .add({ "output", "file", "Write the description here (then: release create --external FILE)", "", { "o" } })
        .positionals(1, 2, "add [FILE]");
    return line;
}

// The "installer" object from the options; nullopt (and *why) when a value is wrong.
std::optional<Json> ExternalCommand::installerOf(const base::CommandLine& p, const std::string& typeName,
                                                 std::string* why)
{
    Json inst;
    inst.set("type", typeName);

    if (p.isSet("arg"))
    {
        inst.set("args", strings(p.values("arg")));
    }

    for (const std::string key : { "success-code", "reboot-code" })
    {
        const auto currentCodes = codes(p.values(key), why);

        if (!currentCodes)
        {
            return std::nullopt;
        }

        if (!currentCodes->array().empty())
        {
            inst.set(base::Text::replaceAll(key, "-", "_") + "s", *currentCodes);
        }
    }

    if (p.isSet("timeout-min"))
    {
        inst.set("timeout_min", std::atoi(p.value("timeout-min").c_str()));
    }

    if (p.isSet("attended"))
    {
        inst.set("attended", true);
    }

    if (p.isSet("uninstall") || p.isSet("uninstall-program") || p.isSet("uninstall-arg"))
    {
        Json object = Json::Object();

        if (p.isSet("uninstall-program"))
        {
            object.set("program", p.value("uninstall-program"));
        }

        if (p.isSet("uninstall-arg"))
        {
            object.set("args", strings(p.values("uninstall-arg")));
        }

        inst.set("uninstall", object);
    }

    if (p.isSet("root"))
    {
        inst.set("root", p.value("root"));
    }

    if (p.isSet("signer-subject") || p.isSet("signer-team"))
    {
        inst.set("signer", Json().set("subject", p.value("signer-subject")).set("team_id", p.value("signer-team")));
    }

    if (p.isSet("license-name"))
    {
        inst.set("license", Json()
                                .set("name", p.value("license-name"))
                                .set("text_url", p.value("license-url"))
                                .set("sha256", p.value("license-sha256")));
    }

    if (!InstallerSpec::fromJson(inst, why))
    {
        return std::nullopt;
    }

    return inst;
}

std::optional<std::vector<publish::ExternalInput>> ExternalCommand::load(const std::vector<std::string>& specFiles,
                                                                         std::string* why)
{
    std::vector<publish::ExternalInput> result;

    for (const std::string& path : specFiles)
    {
        const auto text = base::Fs::readFile(path, 1 << 20);

        if (!text)
        {
            *why = "cannot read " + path;
            return std::nullopt;
        }

        std::string pe;
        const auto doc = Json::parse(*text, &pe);

        if (!doc || !doc->isObject())
        {
            *why = path + ": not a JSON object: " + (pe.empty() ? "not an object" : pe);
            return std::nullopt;
        }

        std::string parseWhy;
        const auto installer = InstallerSpec::fromJson((*doc)["installer"], &parseWhy);

        if (!installer)
        {
            *why = path + ": " + parseWhy;
            return std::nullopt;
        }

        publish::ExternalInput input;
        input.platform = (*doc)["platform"].asString();
        input.installer = *installer;
        input.url = (*doc)["url"].asString();
        input.sha256 = (*doc)["sha256"].asString();
        input.size = (*doc)["size"].asInt();

        if (const std::string& file = (*doc)["file"].asString(); !file.empty())
        {
            input.file = base::Fs::path(file).is_relative()
                             ? base::Fs::utf8(base::Fs::path(path).parent_path() / base::Fs::path(file))
                             : file;
        }

        if (!input.url.empty() && (input.sha256.empty() || input.size <= 0))
        {
            std::cerr << "measuring " << input.url << " (once, at publish time)…\n";
            std::string mwhy;
            const auto measured = measureUrl(input.url, &mwhy);

            if (!measured)
            {
                *why = input.url + ": " + mwhy;
                return std::nullopt;
            }

            input.sha256 = measured->sha256;
            input.size = measured->size;
        }

        result.push_back(std::move(input));
    }

    return result;
}

int ExternalCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine line = options();
    std::string why;
    const bool parsed = line.parse(args, &why);
    const auto& pos = line.positional();

    if (!parsed || line.helpRequested() || pos[0] != "add" || !line.isSet("output") || !line.isSet("platform") ||
        (pos.size() == 2) == line.isSet("url"))
    {
        if (!why.empty())
        {
            std::cerr << "error: " << why << "\n";
        }

        std::cerr
            << "usage: updraftctl external add (FILE | --url URL) --platform ID [--type T] [--arg A]... [--success-code N]... -o SPEC.json\n";

        if (line.helpRequested())
        {
            std::cerr << "\n" << line.helpText();
        }

        return line.helpRequested() ? kOk : kUsage;
    }

    const std::string file = pos.size() == 2 ? pos[1] : std::string();
    std::string typeName = line.value("type").empty() ? "auto" : line.value("type");

    if (typeName == "auto")
    {
        if (file.empty())
        {
            std::cerr << "error: --type is needed with --url (nothing local to look at)\n";
            return kUsage;
        }

        const auto type = packager::InstallerSniffer::typeOf(file, line.value("platform"), &why);

        if (!type)
        {
            std::cerr << "error: " << why << "\n";
            return kFail;
        }

        typeName = InstallerSpec::typeName(*type);
    }

    const auto inst = installerOf(line, typeName, &why);

    if (!inst)
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    Json spec;
    spec.set("platform", line.value("platform")).set("installer", *inst);

    if (!file.empty())
    {
        spec.set("file", absolute(file));
    }
    else
    {
        spec.set("url", line.value("url"));

        if (line.isSet("sha256"))
        {
            spec.set("sha256", base::Text::lower(line.value("sha256")));
        }

        if (line.isSet("size"))
        {
            spec.set("size", std::int64_t(std::atoll(line.value("size").c_str())));
        }
    }

    const std::string output = line.value("output");
    std::ofstream out(base::Fs::path(output + ".tmp"), std::ios::binary | std::ios::trunc);
    out << spec.dump(4) << "\n";

    std::error_code ec;
    if (!out.flush() ||
        (out.close(), std::filesystem::rename(base::Fs::path(output + ".tmp"), base::Fs::path(output), ec), ec))
    {
        std::cerr << "error: cannot write " << output << "\n";
        return kFail;
    }

    std::cout << "wrote " << output << " (" << typeName
              << (file.empty() ? ", pinned to the vendor's address" : ", hosted with the release") << ")\n"
              << "next: updraftctl release create ... --product P --version V --external " << output << "\n";
    return kOk;
}
