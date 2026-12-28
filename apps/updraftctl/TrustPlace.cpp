#include "TrustPlace.h"

#include "FleetCommand.h"

#include "updraft/base/Fs.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/RootChain.h"
#include "updraft/publish/ReleaseFolder.h"

#include <filesystem>

using namespace updraft;
using base::Fs;
using base::Json;
using certs::RenewalRound;
using certs::TrustEditor;

void TrustPlace::add(base::CommandLine* p)
{
    p->add(
    {
        "server", "url",
        "Work with the trust file and the requests on this fleet server; what changes is published there", ""
    })
        .add(
            {
                "token-file", "file",
                "File with the token for --server, - = standard input (default: your sign-in; only an admin can change something)",
                ""
            })
        .add(
        {
            "round", "file",
            "Instead of --server: what `cert status --server URL --out FILE` wrote, where the root is kept offline", ""
        });
}

std::optional<Json> TrustPlace::ask(const std::string& method, const std::string& path, const std::string& body,
                                    std::string* why) const
{
    const std::string server = m_p.value("server");

    return FleetCommand::callRaw(server, FleetCommand::tokenFor(server, m_p.value("token-file")), method, path, body,
                                 why);
}

std::optional<RenewalRound> TrustPlace::read(std::string* why) const
{
    if (onServer())
    {
        const auto answer = ask("GET", "/admin/requests", {}, why);

        return answer ? RenewalRound::parse(*answer, why) : std::nullopt;
    }

    if (m_p.isSet("round"))
    {
        const auto text = Fs::readFile(m_p.value("round"), RenewalRound::kMaxBytes, why);
        const auto parsed = text ? Json::parse(*text, why) : std::nullopt;

        return parsed ? RenewalRound::parse(*parsed, why) : std::nullopt;
    }

    if (!m_p.isSet("trust"))
    {
        *why = "say where the trust file is: --server URL, --round FILE or --trust FILE";

        return std::nullopt;
    }

    RenewalRound round;
    const std::string file = m_p.value("trust");
    const std::string roots = RootChain::beside(file);

    if (!Fs::existsAny(file))
    {
        return round; // the first account makes it
    }

    for (const auto& [path, into] :
    {
        std::pair{ file, &round.json },
        std::pair{ file + ".sig", &round.signature },
        std::pair{ roots, &round.roots }
    })
    {
        if (path == roots && !Fs::existsAny(roots))
        {
            continue;
        }

        const auto bytes = Fs::readFile(path, TrustFile::kMaxBytes, why);

        if (!bytes)
        {
            return std::nullopt;
        }

        *into = *bytes;
    }

    const std::string folder = Fs::utf8(Fs::path(Fs::absolutePath(file)).parent_path());

    const auto wanted = [](const std::string&, const std::string&)
    {
        return true;
    };

    for (auto& m : publish::ReleaseFolder::manifests(
             folder, wanted, { RenewalRound::kMaxReleases, RenewalRound::kMaxBytes }, &round.leftOut))
    {
        round.releases.push_back({ std::move(m.json), std::move(m.signature) });
    }

    if (const auto catalog = Fs::readFile(Catalog::beside(file), Catalog::kMaxBytes))
    {
        round.addGrants(*catalog);
    }

    return round;
}

std::string TrustPlace::writeFiles(const TrustEditor::Signed& next, const std::string& roots) const
{
    using Access = Fs::Access;
    const std::string file = m_p.value("trust");
    std::string why;

    if (!roots.empty() && !Fs::writeFileAtomic(RootChain::beside(file), roots, Access::KeepOrShared, &why))
    {
        return why; // the chain first: alone it changes nothing
    }

    return Fs::writeFileAtomic(file, next.json, Access::KeepOrShared, &why) &&
                   Fs::writeFileAtomic(file + ".sig", next.signature, Access::KeepOrShared, &why)
               ? std::string()
               : why;
}

std::string TrustPlace::write(const RenewalRound& from, const TrustEditor::Signed& next, const std::string& roots,
                              std::string* said) const
{
    const Json answer = from.answer(next, roots);
    std::string why;

    if (onServer())
    {
        *said = "published on " + m_p.value("server");

        return send(answer);
    }

    if (m_p.isSet("round"))
    {
        if (!m_p.isSet("out"))
        {
            return "--round needs --out FILE, for what goes back";
        }

        *said = "wrote " + m_p.value("out") + ". Take it back and publish it: updraftctl cert publish " +
                m_p.value("out") + " --server URL";

        return Fs::writeFileAtomic(m_p.value("out"), answer.dump(1) + "\n", Fs::Access::KeepOrShared, &why)
                   ? std::string()
                   : why;
    }

    *said = "wrote " + m_p.value("trust") + " (+ .sig" + (roots.empty() ? "" : ", roots.json") +
            "). Publish them beside channels.json; until then nothing changes for the machines";

    return writeFiles(next, roots);
}

std::string TrustPlace::send(const Json& answer) const
{
    std::string why;

    return ask("POST", "/admin/trust", answer.dump(), &why) ? std::string() : why;
}

std::optional<Json> TrustPlace::machines(std::string* why) const
{
    const auto all = ask("GET", "/admin/machines", {}, why);

    return all ? std::optional((*all)["machines"]) : std::nullopt;
}

std::string TrustPlace::leave(const std::string& request) const
{
    std::string why;

    return ask("POST", "/admin/requests", Json().set("request", request).dump(), &why) ? std::string() : why;
}
