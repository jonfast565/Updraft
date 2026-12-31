#include "Installs.h"

#include "../Arguments.h"
#include "../Words.h"
#include "updraft/base/Result.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/Setup.h"
#include "updraft/legacy/SignerCheck.h"
#include "updraft/legacy/State.h"

#include <utility>

namespace updraft::legacy
{

using base::Text;
using base::Version;

Installs::Installs(Common& common, Record& record, OfferFinder& offerFinder, Fetcher& fetcher, OwnChange& ownChange)
    : m_common(common),
      m_record(record),
      m_offerFinder(offerFinder),
      m_fetcher(fetcher),
      m_ownChange(ownChange)
{}

bool Installs::install(const std::string& name, std::string* why)
{
    const Product* product = m_common.config.product(name);

    if (!product)
    {
        *why = name + " is not in the settings";

        return false;
    }

    const auto it = m_common.offers.find(name);

    if (it == m_common.offers.end())
    {
        *why = "Not checked yet";

        return false;
    }

    const Offer offer = it->second;

    if (offer.kind == Offer::Kind::Ready)
    {
        return run(*product, offer, why);
    }

    *why = offer.kind == Offer::Kind::Current ? name + " is up to date" : offer.reason;

    return false;
}

void Installs::installThese(const std::vector<const Product*>& all)
{
    m_common.step.of = int(all.size());

    for (const Product* p : all)
    {
        std::string why; // kept in the state, where status() reads it

        run(*p, Offer(m_common.offers[p->name]), &why);
        ++m_common.step.number;
    }

    m_common.step = {};
    m_common.host.step(m_common.step);
}

std::string Installs::runUninstaller(const InstallerSpec& spec, const Version& version) const
{
    RunRequest request;
    request.file = Text::replaceAll(spec.uninstall->program, "{root}", spec.root);
    request.folder = m_common.host.paths().join(m_common.folder, "work");
    request.args = spec.uninstall->args;

    for (std::string& a : request.args)
    {
        a = Text::replaceAll(a, "{root}", spec.root);
    }

    request.timeoutSeconds = spec.timeoutMinutes * 60;
    m_common.host.working("Removing " + version.toString());

    const RunResult result = m_common.host.runInstalled(request);

    if (result.end == RunResult::End::Exited &&
        (Words::has(spec.successCodes, result.exitCode) || Words::has(spec.rebootCodes, result.exitCode)))
    {
        return {};
    }

    if (result.end == RunResult::End::Exited)
    {
        return "Its uninstaller ended with code " + std::to_string(result.exitCode);
    }

    return result.error.empty() ? "Its uninstaller did not finish" : "Its uninstaller: " + result.error;
}

// The older one is fetched and checked before anything is removed.
bool Installs::rollBack(const std::string& name, std::string* why, bool byItself)
{
    if (!m_offerFinder.known(name, why))
    {
        return false;
    }

    const Product& product = *m_common.config.product(name);
    const ProductState before = m_common.state.products[name];

    if (!before.installed || !before.previous || !(*before.previous < *before.installed))
    {
        *why = "There is no earlier version to go back to";

        return false;
    }

    const Offer older = m_offerFinder.exactly(product, *before.previous, OfferFinder::For::Back);

    if (older.kind != Offer::Kind::Ready)
    {
        *why = older.reason;

        return false;
    }

    if (*why = byItself || older.olderToo ? std::string() : m_offerFinder.undoRefusal(product, before); !why->empty())
    {
        return false;
    }

    return goBack(product, older, true, why);
}

bool Installs::goBack(const Product& product, const Offer& older, bool chosen, std::string* why)
{
    const Version leaving = *m_common.state.products[product.name].installed;
    const Offer current = m_offerFinder.exactly(product, leaving, OfferFinder::For::Leaving);
    std::string file;
    *why = m_offerFinder.uninstallRefusal(product, current, older);

    if (why->empty())
    {
        *why = m_fetcher.fetch(product, older, &file);
    }

    if (!why->empty())
    {
        return false;
    }

    const bool vendor = current.artifact.external() && !m_common.host.replaces(Paths::extension(OfferFinder::fileName(
                                                           current.artifact))); // else the older one takes its place
    if (*why = vendor ? runUninstaller(*current.artifact.installer, leaving) : std::string(); !why->empty())
    {
        std::string unsaved;

        m_record.remember(product, Attempt::Result::Failed, chosen ? leaving : *older.version,
                          "Could not be rolled back: " + *why, &unsaved);
        return false;
    }

    State next = m_common.state;
    ProductState& state = next.products[product.name];

    if (chosen)
    {
        state.skipped = leaving;
    }

    state.later.reset();

    if (older.artifact.external())
    {
        // the newer one is gone; a package takes its place in one step
        next.had[product.name] = leaving;
        state.previous.reset();
        state.installed.reset();
        state.installedAt.reset();
        state.installer.clear();
    }

    if (!m_common.save(std::move(next), why))
    {
        return false;
    }

    Product plain = product;

    plain.healthCheck.clear(); // the way out is never blocked by it

    const bool done = execute(plain, older, file, why);

    m_common.offers[product.name] = m_offerFinder.offerFor(*m_common.policy, product);
    return done;
}

bool Installs::reinstall(const std::string& name, std::string* why)
{
    if (!m_offerFinder.known(name, why))
    {
        return false;
    }

    const Product& product = *m_common.config.product(name);
    const auto installed = m_common.state.products[name].installed;

    if (!installed)
    {
        *why = name + " is not installed";

        return false;
    }

    const Offer again = m_offerFinder.exactly(product, *installed);

    if (again.kind != Offer::Kind::Ready)
    {
        *why = again.reason;

        return false;
    }

    const Offer offered = m_common.offers[name];
    const bool done = run(product, again, why);

    m_common.offers[name] = offered; // a newer one is still on offer
    return done;
}

void Installs::installAll()
{
    std::vector<const Product*> all;

    for (const Product& p : m_common.config.products)
    {
        const Offer& offer = m_common.offers[p.name];
        const bool skipped = m_common.state.products[p.name].skipped == offer.version;
        if (!skipped && offer.kind == Offer::Kind::Ready && !offer.attended())
        {
            all.push_back(&p);
        }
    }

    installThese(all);
}

bool Installs::run(const Product& product, const Offer& offer, std::string* why)
{
    std::string file;
    bool settings = false;
    *why = m_offerFinder.grantRefusal(offer.artifact, product,
                                      &settings); // once more: the trust file may have changed since the offer was made

    if (why->empty() && offer.back)
    {
        return goBack(product, offer, false, why);
    }

    if (why->empty())
    {
        *why = m_fetcher.fetch(product, offer, &file);
    }

    if (!why->empty())
    {
        // nothing ran, so nothing is recorded: the next check may try again
        m_common.offers[product.name] =
        {
            Offer::Kind::Refused,
            offer.version,
            *why,
            {},
            {},
            settings
        };

        return false;
    }

    return execute(product, offer, file, why);
}

std::string Installs::health(const Product& product) const
{
    if (product.healthCheck.empty())
    {
        return {};
    }

    m_common.host.working("Checking " + product.name);

    RunRequest request;
    request.file = product.healthCheck[0];
    request.folder = m_common.host.paths().join(m_common.folder, "work");

    request.args.assign(product.healthCheck.begin() + 1, product.healthCheck.end());
    request.timeoutSeconds = product.healthCheckSeconds;

    const RunResult result = m_common.host.runInstalled(request);

    if (result.end == RunResult::End::Exited && result.exitCode == 0)
    {
        return {};
    }

    if (result.end == RunResult::End::Exited)
    {
        return "code " + std::to_string(result.exitCode);
    }

    return result.end == RunResult::End::TimedOut
               ? "not finished after " + std::to_string(request.timeoutSeconds) + " s"
           : result.error.empty() ? "no answer"
                                  : result.error;
}

std::string Installs::signerProblem(const std::string& file, const InstallerSpec::Signer& signer) const
{
    SignerCheck* signers = m_common.host.signers();

    return signers ? signers->problem(file, signer) : "The vendor's signature cannot be checked here";
}

RunResult Installs::runInstaller(const Product& product, const Offer& offer, const std::string& file)
{
    const InstallerSpec& spec = *offer.artifact.installer;

    m_common.say("Checking", product, offer);

    RunResult result;

    if (!Files::matches(m_common.host, file, offer.artifact.size,
                        offer.artifact.sha256)) // once more, right before it runs
    {
        result.error = "The file changed on this computer before it could run";
    }
    else if (result.error = spec.signer ? signerProblem(file, *spec.signer) : std::string(); result.error.empty())
    {
        m_common.say("Installing", product, offer);
        result = m_common.host.run(
        {
            file,
            m_common.host.paths().join(m_common.folder, "work"),
            spec.type,
            Arguments::of(spec, file),
            spec.timeoutMinutes * 60,
            offer.artifact.size,
            spec.attended,
            m_common.config.applications,
            {},
            spec.signer
        });
    }

    return result;
}

bool Installs::execute(const Product& product, const Offer& offer, const std::string& file, std::string* why)
{
    if (!offer.artifact.external())
    {
        return setUp(product, offer, file, why);
    }

    const InstallerSpec& spec = *offer.artifact.installer;

    if (!m_record.remember(product, Attempt::Result::Started, *offer.version, {}, why))
    {
        return false; // no record, no run
    }

    const RunResult result = runInstaller(product, offer, file);
    bool restart = offer.artifact.requiresReboot;
    const Attempt end = judge(spec, result, &restart);

    if (result.end == RunResult::End::Exited || result.end == RunResult::End::NotStarted)
    {
        m_common.host.remove(file); // else it may still be in use
    }

    if (end.result == Attempt::Result::Installed)
    {
        m_common.state.products[product.name].installer = spec.toJson().dump();
    }

    if (end.result == Attempt::Result::Installed && restart)
    {
        m_common.state.products[product.name].restartAsked = m_common.host.now();
    }

    if (end.result == Attempt::Result::Installed && !restart) // after a restart it could only be wrong now
    {
        if (const std::string ill = health(product); !ill.empty())
        {
            return unhealthy(product, offer, ill, why);
        }
    }

    std::string unsaved;
    const bool saved = m_record.remember(product, end.result, *offer.version, end.message, &unsaved);

    if (end.result == Attempt::Result::Installed)
    {
        m_common.offers[product.name] =
        {
            Offer::Kind::Current,
            {},
            {},
            {}
        };
    }

    *why = saved ? end.message : unsaved;

    return saved && end.result != Attempt::Result::Failed;
}

bool Installs::setUp(const Product& product, const Offer& offer, const std::string& file, std::string* why)
{
    if (product.self && !m_common.takesOver && !m_ownChange.inPlace())
    {
        return m_ownChange.handOver(product, offer, file, why);
    }

    const auto before = m_common.state.products[product.name].installed;
    const int way = before ? Version::compare(*offer.version, *before) : 0;

    if (!m_record.remember(product, Attempt::Result::Started, *offer.version, {}, why))
    {
        return false; // no record, no run
    }

    m_common.say("Checking", product, offer);

    Setup setup(m_common.host, m_common.folder);
    bool restart = offer.artifact.requiresReboot;
    std::string failed;
    std::string unsaved;

    if (!Files::matches(m_common.host, file, offer.artifact.size, offer.artifact.sha256))
    {
        failed = "The file changed on this computer before it could be opened";
    }
    else
    {
        m_common.say("Installing", product, offer);
        failed = setup.install(file,
                               {
                                   product.name, offer.version->toString(), before ? before->toString() : "",
                                   !before   ? "install"
                                   : way > 0 ? "upgrade"
                                   : way < 0 ? "downgrade"
                                             : "repair",
                                   m_common.config.applications, 3600, product.self ? m_common.folder : std::string(),
                                   offer.artifact.size
                               },
                               &restart);
    }

    m_common.host.remove(file);

    if (failed.empty() && product.self)
    {
        if (failed = m_ownChange.proof(m_common.folder, *offer.version); !failed.empty())
        {
            setup.putBack();
        }
    }

    if (const std::string ill = failed.empty() && !restart ? health(product) : std::string(); !ill.empty())
    {
        const std::string left = setup.putBack();

        failed = "Health check failed (" + ill + ")" +
                 (!left.empty() ? ". " + left
                  : before      ? ", back to " + before->toString()
                                : ", and removed again");
    }

    if (failed.empty())
    {
        if (failed = setup.keep(); !failed.empty())
        {
            setup.putBack();
        }
    }

    return m_record.finished(product, offer, restart, failed, why);
}

bool Installs::replaceBy(const std::string& name, const std::string& version, std::string* why)
{
    if (!m_offerFinder.known(name, why))
    {
        return false;
    }

    const Product& product = *m_common.config.product(name);
    const auto wanted = Version::parse(version);

    if (!m_common.takesOver || !product.self || !wanted || !m_ownChange.byCopy())
    {
        *why = "Updraft does this by itself";

        return false;
    }

    const Offer offer = m_offerFinder.exactly(
        product, *wanted, *wanted < Common::version() ? OfferFinder::For::Back : OfferFinder::For::Install);
    std::string file;
    bool restart = false;
    std::string failed = offer.kind == Offer::Kind::Ready ? m_fetcher.fetch(product, offer, &file) : offer.reason;

    failed = m_ownChange.replace(product, offer, file, failed, &restart);

    return m_record.finished(product, { offer.kind, *wanted, {}, {} }, restart, failed, why);
}

bool Installs::takeOver(const std::string& name, std::string* why)
{
    if (!m_offerFinder.known(name, why))
    {
        return false;
    }

    const Product& product = *m_common.config.product(name);
    const Offer me = m_offerFinder.exactly(product, Common::version());

    if (!product.self || me.kind != Offer::Kind::Ready)
    {
        *why = product.self ? me.reason : name + " is not Updraft itself";

        return product.self &&
               m_record.finished(product, { me.kind, Common::version(), {}, {} }, false, me.reason, why);
    }

    return run(product, me, why);
}

// The new version is there, but does not work: back to the one before, where that is possible.
bool Installs::unhealthy(const Product& product, const Offer& offer, const std::string& ill, std::string* why)
{
    ProductState& state = m_common.state.products[product.name];

    if (state.installed && *state.installed != *offer.version)
    {
        state.previous = state.installed;
    }

    state.installed = offer.version;
    state.installedAt = m_common.host.now();

    m_common.offers[product.name] =
    {
        Offer::Kind::Current,
        {},
        {},
        {}
    };

    const std::string said = "Health check failed (" + ill + ")";
    std::string back;

    if (!m_record.remember(product, Attempt::Result::Failed, *offer.version, said, why))
    {
        return false;
    }

    const bool older = state.previous && *state.previous < *offer.version && rollBack(product.name, &back, true);
    *why = said + (older          ? ", back to " + m_common.state.products[product.name].installed->toString()
                   : back.empty() ? ""
                                  : ". " + back);

    return false;
}

// Only an exit code the manifest lists is a success.
Attempt Installs::judge(const InstallerSpec& spec, const RunResult& r, bool* restart) const
{
    using R = Attempt::Result;

    const auto as = [](R result, std::string message)
    {
        return Attempt
        {
            result,
            {},
            {},
            std::move(message)
        };
    };

    switch (r.end)
    {
    case RunResult::End::NotStarted:
        return as(R::Failed, r.error.empty() ? "Could not be started" : r.error);
    case RunResult::End::TimedOut:
        return as(R::Failed,
                  "Not finished after " + std::to_string(spec.timeoutMinutes) + " min; parts of it may still run");
    case RunResult::End::Unknown:
        return as(R::Opened, "Opened: finish it in its own window");
    case RunResult::End::Exited:
        break;
    }

    if (spec.attended)
    {
        return as(R::Opened, "Opened: finish it in its own window");
    }

    if (Words::has(spec.rebootCodes, r.exitCode))
    {
        *restart = true;

        return as(R::Installed, {});
    }

    if (Words::has(spec.successCodes, r.exitCode))
    {
        return as(R::Installed, {});
    }

    return as(R::Failed, "Ended with code " + std::to_string(r.exitCode));
}

} // namespace updraft::legacy
