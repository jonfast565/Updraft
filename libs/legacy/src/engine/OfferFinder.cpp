#include "OfferFinder.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/Release.h"
#include "updraft/legacy/State.h"
#include "updraft/model/GoingBack.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/ProductPolicy.h"
#include "updraft/model/UndoRule.h"

#include <optional>
#include <utility>

namespace updraft::legacy
{

using base::Text;
using base::Version;

OfferFinder::OfferFinder(Common& common, OwnChange& ownChange)
    : m_common(common),
      m_ownChange(ownChange)
{}

void OfferFinder::noteOffers()
{
    State next = m_common.state;
    bool changed = false;

    for (const auto& [name, offer] : m_common.offers)
    {
        const bool open = offer.kind == Offer::Kind::Ready || offer.kind == Offer::Kind::Waiting;
        if (!open || next.products[name].offered == offer.version)
        {
            continue;
        }

        next.products[name].offered = offer.version;
        next.products[name].since = m_common.host.now();
        changed = true;
    }

    std::string why; // not kept: the clock starts at a later check
    if (changed)
    {
        m_common.save(std::move(next), &why);
    }
}

base::Result<Manifest> OfferFinder::manifest(const Product& product, const Version& version) const
{
    const auto check = [this](const Release::Signed& f)
    {
        return m_common.trust.verifyRelease(f.bytes, f.signature, m_common.scopeId(), m_common.host.now());
    };

    return Release::manifest(m_common.host, m_common.config, product, version, check);
}

// As ReleaseDesk::resolved: an older version only where a person allowed it.
Resolution OfferFinder::resolved(const Policy& policy, const ResolveContext& ctx) const
{
    const auto gone = m_common.state.had.find(ctx.product);
    const auto had =
        ctx.installed || gone == m_common.state.had.end() ? ctx.installed : std::optional<Version>(gone->second);

    return GoingBack(m_common.trust, policy, m_common.state.policies.newestBy(), m_common.scopeId(),
                     m_common.host.now())
        .check(policy.resolve(ctx), ctx, had);
}

std::vector<std::string> OfferFinder::ownGroups() const
{
    return m_common.config.own.empty() ? m_common.config.hostGroups : ResolveContext::groupsIn(m_common.config.own);
}

ResolveContext OfferFinder::contextOf(const Product& product) const
{
    ResolveContext context
    {
        product.name,
        product.channel,
        m_common.host.platform(),
        m_common.machineId(),
        m_common.config.hostGroups,
        {},
        ownGroups()
    };

    if (const auto known = m_common.state.products.find(product.name); known != m_common.state.products.end())
    {
        context.installed = known->second.installed;
    }

    return context;
}

Offer OfferFinder::offerFor(const Policy& policy, const Product& product) const
{
    const ResolveContext ctx = contextOf(product);
    const Resolution resolution = resolved(policy, ctx);
    using Action = Resolution::Action;

    if (product.own && resolution.target && resolution.action != Action::None &&
        isNotForHere(product, *resolution.target))
    {
        return { Offer::Kind::Current, {}, {}, {} }; // nobody named it here, so that is no news for anybody
    }

    if (resolution.needsPerson)
    {
        return
        {
            Offer::Kind::Refused,
            resolution.target,
            "The publisher goes back to " + resolution.target->toString() + ". An administrator has to allow it",
            {}
        };
    }

    if (resolution.action == Action::Blocked)
    {
        return { Offer::Kind::Refused, resolution.target, resolution.reason, {} };
    }

    if (resolution.action == Action::Downgrade)
    {
        return backTo(product, *resolution.target);
    }

    if (resolution.action == Action::None)
    {
        return { Offer::Kind::Current, {}, ctx.installed ? std::string() : resolution.reason, {} };
    }

    return offerOf(policy, product, ctx, resolution);
}

bool OfferFinder::isNotForHere(const Product& product, const Version& version) const
{
    const auto manifest = this->manifest(product, version);

    return manifest && !manifest->artifactFor(platformOf(product));
}

Offer OfferFinder::offerOf(const Policy& policy, const Product& product, const ResolveContext& ctx,
                           const Resolution& resolution) const
{
    const auto manifest = this->manifest(product, *resolution.target);

    if (!manifest)
    {
        return { Offer::Kind::Refused, resolution.target, manifest.error().message, {} };
    }

    bool settings = false;
    if (const std::string why = refusal(*manifest, product, &settings); !why.empty())
    {
        return { Offer::Kind::Refused, resolution.target, why, {}, {}, settings };
    }

    if (ctx.installed && !manifest->upgradeFrom.contains(*ctx.installed))
    {
        return { Offer::Kind::Refused, resolution.target, "Cannot be installed over " + ctx.installed->toString(), {} };
    }

    const Artifact& artifact = *manifest->artifactFor(platformOf(product));
    Offer offer
    {
        Offer::Kind::Ready,
        resolution.target,
        {},
        artifact,
        manifest->notesMarkdown
    };

    const PolicyTarget target = PolicyTarget::of(policy, ctx, resolution);

    offer.forceAfterHours = target.forceAfterHours;
    offer.floor = target.floor;
    offer.until = target.waitsUntil(m_common.host.now());

    if (!offer.until)
    {
        return offer;
    }

    offer.kind = Offer::Kind::Waiting;
    offer.reason = "Not before " + Common::when(*offer.until);
    return offer;
}

Offer OfferFinder::backTo(const Product& product, const Version& version) const
{
    Offer older = exactly(product, version);

    const Offer current = exactly(product, *m_common.state.products.at(product.name).installed, For::Leaving);
    const std::string why = older.kind == Offer::Kind::Ready ? uninstallRefusal(product, current, older) : older.reason;
    if (!why.empty())
    {
        return
        {
            Offer::Kind::Refused,
            version,
            "The publisher goes back to " + version.toString() + ". " + why,
            {},
            {},
            older.settings
        };
    }

    older.back = true;
    return older;
}

// For going back and installing again: a person's choice, but never of a version the publisher recalled. For::Leaving:
// it is only asked how that version goes away, and a recalled one should.
Offer OfferFinder::exactly(const Product& product, const Version& version, For what) const
{
    const auto refused = [&](std::string why)
    {
        return Offer
        {
            Offer::Kind::Refused,
            version,
            std::move(why),
            {}
        };
    };

    const ProductPolicy* policy = m_common.policy ? m_common.policy->product(product.name) : nullptr;

    if (!policy)
    {
        return refused("The publisher's list does not have " + product.name);
    }

    if (what != For::Leaving && policy->isRecalled(version))
    {
        return refused(version.toString() + " was recalled by its publisher");
    }

    const auto manifest = this->manifest(product, version);

    if (!manifest)
    {
        return refused(manifest.error().message);
    }

    bool settings = false;
    if (const std::string why = refusal(*manifest, product, &settings, what); !why.empty())
    {
        Offer no = refused(why);
        no.settings = settings;

        return no;
    }

    Offer offer
    {
        Offer::Kind::Ready,
        version,
        {},
        *manifest->artifactFor(platformOf(product)),
        manifest->notesMarkdown
    };

    offer.undoable = manifest->undoAllowed;
    offer.olderToo = manifest->downgradeAllowed;
    return offer;
}

std::string OfferFinder::platformOf(const Product& product) const
{
    return product.self ? m_ownChange.platform() : m_common.host.platform();
}

std::string OfferFinder::refusal(const Manifest& m, const Product& product, bool* settings, For what) const
{
    if (m.minAgent && *m.minAgent > Common::version())
    {
        return "Needs Updraft " + m.minAgent->toString();
    }

    const Artifact* artifact = m.artifactFor(platformOf(product));

    if (!artifact)
    {
        return "Not made for this system (" + platformOf(product) + ")";
    }

    if (const std::string why = product.self ? m_ownChange.refusal(*artifact) : std::string(); !why.empty())
    {
        return why;
    }

    if (!product.healthCheck.empty() && !m_common.host.tellsHowItEnded(product.healthCheck[0]))
    {
        return "This system cannot run the health check in the settings";
    }

    if (!artifact->external())
    {
        if (!m_common.host.computer())
        {
            return "Updraft packages cannot be installed on this system";
        }

        if (!artifact->url.empty() || !Paths::validName(artifact->asset))
        {
            return "The file's name cannot be used here";
        }

        return what == For::Leaving ? std::string() : grantRefusal(*artifact, product, settings, what);
    }

    Address vendor;
    if (const std::string why = artifact->url.empty() ? std::string() : vendorAddress(*artifact, &vendor); !why.empty())
    {
        return why;
    }

    const std::string name = fileName(*artifact);

    if (!Paths::validName(name))
    {
        return "The file's name cannot be used here";
    }

    if (artifact->installer->signer && !m_common.canCheck(*artifact->installer->signer, Paths::extension(name)))
    {
        return "The vendor's signature cannot be checked here";
    }

    const std::string system = m_common.host.refusal(*artifact->installer, Paths::extension(name));
    if (!system.empty())
    {
        return system;
    }

    return what == For::Leaving ? std::string() : grantRefusal(*artifact, product, settings, what);
}

std::string OfferFinder::fileName(const Artifact& a)
{
    return a.url.empty() ? a.asset : a.url.substr(a.url.rfind('/') + 1);
}

// A file that stays on the vendor's server, named by its address, size and SHA-256.
std::string OfferFinder::vendorAddress(const Artifact& a, Address* from) const
{
    if (!m_common.host.speaksHttps())
    {
        return "The vendor's web address cannot be used here: publish the file itself";
    }

    std::string why;
    const auto address = Address::parse(a.url, m_common.host.paths(), &why, true);

    if (!address || address->kind() != Address::Kind::Https)
    {
        return "The vendor's web address cannot be used here";
    }

    *from = *address;

    return {};
}

InstallGate::Result OfferFinder::gate(const Product& product, const Offer& offer) const
{
    const auto it = m_common.state.products.find(product.name);
    const ProductState state = it == m_common.state.products.end() ? ProductState{} : it->second;
    const bool chosen = state.later && offer.version && state.later->version == *offer.version;
    InstallGate::Inputs in;
    in.now = m_common.host.now();
    in.publisherNext = offer.until;
    in.automatic = product.automatic;
    in.approved = chosen;

    if (chosen)
    {
        in.chosen = state.later->at;
    }

    in.since = state.since;
    in.floor = offer.floor;
    in.forceAfterHours = offer.forceAfterHours;
    in.schedule = product.schedule.empty() ? &m_common.config.schedule : &product.schedule;
    in.window = &m_common.config.window;
    return InstallGate::decide(in);
}

// A version that was tried before, however it ended, waits for a person; so does an installer that asks questions.
bool OfferFinder::due(const Product& product) const
{
    const auto found = m_common.offers.find(product.name);

    if (m_common.state.paused || found == m_common.offers.end() || found->second.kind != Offer::Kind::Ready ||
        found->second.attended())
    {
        return false;
    }

    const Offer& offer = found->second;
    const auto it = m_common.state.products.find(product.name);

    if (it == m_common.state.products.end())
    {
        return gate(product, offer).reason.empty();
    }

    const ProductState& state = it->second;

    if (state.skipped == offer.version)
    {
        return false;
    }

    const bool tried = state.last.result != Attempt::Result::None && state.last.version == *offer.version;
    const bool chosen = state.later && state.later->version == *offer.version;

    return (!tried || chosen) && gate(product, offer).reason.empty();
}

bool OfferFinder::known(const std::string& product, std::string* why) const
{
    if (!m_common.config.product(product))
    {
        *why = product + " is not in the settings";

        return false;
    }

    if (!m_common.offers.count(product))
    {
        *why = "Not checked yet";

        return false;
    }

    return true;
}

std::string OfferFinder::uninstallRefusal(const Product& product, const Offer& current, const Offer& older) const
{
    if (current.kind != Offer::Kind::Ready)
    {
        return current.reason;
    }

    const Artifact& artifact = current.artifact;

    if (!artifact.external() && !older.artifact.external())
    {
        return {}; // a package clears away what the other one left
    }

    if (m_common.host.replaces(Paths::extension(fileName(artifact))))
    {
        return {};
    }

    const std::string why =
        artifact.external() ? uninstallerRefusal(*artifact.installer) : "The publisher names no way to uninstall it";

    return why.empty() ? why
                       : why + ": remove " + product.name + " " + current.version->toString() +
                             " by hand, then install the older version";
}

std::string OfferFinder::uninstallerRefusal(const InstallerSpec& spec) const
{
    if (!spec.uninstall || spec.uninstall->program.empty())
    {
        return "The publisher names no way to uninstall it";
    }

    const std::string program = Text::replaceAll(spec.uninstall->program, "{root}", spec.root);

    if (!m_common.host.tellsHowItEnded(program))
    {
        return "This system cannot tell how an uninstaller ended";
    }

    if (!m_common.host.paths().absolute(program))
    {
        return "Its uninstaller has no full path";
    }

    return Text::join(spec.uninstall->args, " ").find("{file}") == std::string::npos
               ? ""
               : "Its uninstaller needs the installer, which is not kept here";
}

std::string OfferFinder::undoRefusal(const Product& product, const ProductState& p) const
{
    const Offer leaving = exactly(product, *p.installed, For::Leaving);

    if (leaving.kind != Offer::Kind::Ready)
    {
        return leaving.reason; // nobody can say then whether it lets people go back
    }

    return UndoRule::refusal(
        { *p.installed, *p.previous, p.previous, leaving.undoable, p.installedAt, m_common.config.undoWindowHours },
        m_common.host.now());
}

// "" = this release may be installed. The settings' own products need a grant only for a vendor's installer.
std::string OfferFinder::grantRefusal(const Artifact& a, const Product& product, bool* settings, For what) const
{
    Address from;
    if (const std::string bad = a.url.empty() ? std::string() : vendorAddress(a, &from); !bad.empty())
    {
        return bad;
    }

    const auto no = InstallPermit::refusal(permitFacts(a, product, what));

    if (no && no->settings)
    {
        *settings = true;
    }

    return no ? no->why : std::string();
}

InstallPermit::Facts OfferFinder::permitFacts(const Artifact& a, const Product& product, For what) const
{
    InstallPermit::Facts facts
    {
        a,
        m_common.config.external.enabled,
        product.chosen && what != For::Back,
        {},
        {},
        {},
        {}
    };

    if (m_common.catalogue)
    {
        facts.grant = m_common.catalogue->grant(product.name, &facts.missing);
    }

    if (const auto it = m_common.accepted.find(product.name); it != m_common.accepted.end())
    {
        facts.accepted.insert(it->second);
    }

    facts.optional = m_common.config.external.withoutGrant && !product.chosen;
    facts.withdrawn = m_common.catalogue && m_common.catalogue->withdrawn(product.name);

    Address from;
    if (!a.url.empty() && vendorAddress(a, &from).empty())
    {
        facts.server = from.server();
    }

    return facts;
}

} // namespace updraft::legacy
