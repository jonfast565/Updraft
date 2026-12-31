#include "StatusWords.h"

#include "updraft/base/Result.h"
#include "updraft/legacy/Attempt.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

StatusWords::StatusWords(Common& common, OfferFinder& offerFinder)
    : m_common(common),
      m_offerFinder(offerFinder)
{}

std::vector<ProductStatus> StatusWords::status() const
{
    std::vector<ProductStatus> out;

    for (const Product& p : m_common.config.products)
    {
        out.push_back(statusOf(p));
    }

    return out;
}

ProductStatus StatusWords::statusOf(const Product& product) const
{
    ProductStatus status;
    status.name = product.name;
    const auto known = m_common.state.products.find(product.name);
    const ProductState state = known == m_common.state.products.end() ? ProductState{} : known->second;
    const auto found = m_common.offers.find(product.name);
    const Offer offer = found == m_common.offers.end() ? Offer{} : found->second;

    if (state.installed)
    {
        status.installed = state.installed->toString();
    }

    if (offer.version)
    {
        status.available = offer.version->toString();
    }

    status.canInstall = offer.kind == Offer::Kind::Ready;

    const bool open = status.canInstall || offer.kind == Offer::Kind::Waiting;

    status.skipped = open && state.skipped == offer.version;
    status.canLater = open && !offer.attended();
    status.canWindow = status.canLater && (!product.schedule.empty() || !m_common.config.schedule.empty() ||
                                           m_common.config.window.enabled);
    status.canReinstall = state.installed && offer.kind != Offer::Kind::NotChecked;

    if (status.canReinstall && state.previous && *state.previous < *state.installed)
    {
        status.previous = state.previous->toString();
    }

    status.restart = state.restartAsked.has_value();
    status.notes = offer.notes;
    status.channel = product.channel;
    status.attended = status.canInstall && offer.attended();
    describe(status, product, state, offer);
    return status;
}

// The most pressing thing first.
void StatusWords::describe(ProductStatus& status, const Product& product, const ProductState& state,
                           const Offer& offer) const
{
    using R = Attempt::Result;
    using K = ProductStatus::Kind;
    const bool same =
        !offer.version ||
        state.last.version == *offer.version; // an older version's trouble is over once a newer one is offered

    if (product.self && m_common.handedOver)
    {
        return tell(&status, K::Restart, "Restart", "Updraft starts again as " + state.last.version.toString());
    }

    if (same && state.last.result == R::Started)
    {
        return tell(&status, K::Failed, "Interrupted",
                    "Interrupted: " + state.last.version.toString() + " may be half installed", "Install it again.");
    }

    if (status.skipped)
    {
        return tell(&status, K::Skipped, "Skipped", "Skipped until there is a version after " + status.available);
    }

    if (offer.kind == Offer::Kind::Waiting)
    {
        return tell(&status, K::Waiting, "Waiting", offer.reason);
    }

    if (offer.kind == Offer::Kind::Refused)
    {
        return tell(&status, K::Blocked, "Blocked", offer.reason,
                    offer.settings ? "This computer's administrator can change that in the settings."
                                   : "Tell whoever publishes it.");
    }

    if (same && state.last.result == R::Failed)
    {
        return tell(&status, K::Failed, "Failed", "Failed: " + state.last.message,
                    "Try again, or tell whoever publishes it.");
    }

    if (same && state.last.result == R::Opened)
    {
        return tell(&status, K::Waiting, "Opened", state.last.message);
    }

    if (status.restart)
    {
        return tell(&status, K::Restart, "Restart", "Restart to finish", "Restart this computer.");
    }

    describeOffer(status, product, state, offer);
}

// Nothing went wrong and nobody has to do anything first.
void StatusWords::describeOffer(ProductStatus& status, const Product& product, const ProductState& state,
                                const Offer& offer) const
{
    using K = ProductStatus::Kind;

    if (offer.kind == Offer::Kind::Ready)
    {
        const auto currentGate = m_offerFinder.gate(product, offer);
        const bool byItself =
            !status.attended && !m_common.state.paused && !currentGate.reason.empty() && currentGate.until;
        const std::string manual = offer.back ? "The publisher goes back to " + status.available : "Ready to install";

        return tell(&status, K::Ready, byItself && currentGate.reason != "approval" ? "Scheduled" : "Ready",
                    byItself ? "Installs by itself after " + Common::when(*currentGate.until) : manual);
    }

    if (product.self && state.installed && *state.installed != Common::version())
    {
        status.renewed = true;

        return tell(&status, K::Restart, "Restart", "Open Updraft again to finish", "Quit Updraft and open it again.");
    }

    if (offer.kind == Offer::Kind::Current && state.installed)
    {
        return tell(&status, K::Current, "Up to date", "Up to date");
    }

    if (offer.kind == Offer::Kind::Current)
    {
        return tell(&status, K::Unknown, "No update", "Nothing to install: " + offer.reason);
    }

    tell(&status, K::Unknown, "Not checked", "Not checked");
}

void StatusWords::tell(ProductStatus* status, ProductStatus::Kind kind, std::string state, std::string message,
                       std::string advice)
{
    status->kind = kind;
    status->state = std::move(state);
    status->message = std::move(message);
    status->advice = std::move(advice);
}

std::string StatusWords::headline(const std::vector<ProductStatus>& all)
{
    using K = ProductStatus::Kind;

    const auto count = [&all](auto what)
    {
        return int(std::count_if(all.begin(), all.end(), what));
    };

    const auto command = [](const ProductStatus& s)
    {
        return s.canInstall && s.kind == K::Ready;
    };

    const int ready = count(command);

    const auto isInTrouble = [](const ProductStatus& s)
    {
        return s.kind == K::Failed || s.kind == K::Blocked;
    };

    const int trouble = count(isInTrouble);
    std::string out;

    if (ready > 0)
    {
        out = std::to_string(ready) + (ready == 1 ? " update ready" : " updates ready");
    }

    if (trouble > 0)
    {
        out += (out.empty() ? "" : ", ") + std::to_string(trouble) +
               (trouble == 1 ? " needs attention" : " need attention");
    }

    if (!out.empty())
    {
        return out;
    }

    const auto needsRestart = [](const ProductStatus& s)
    {
        return s.kind == K::Restart;
    };

    if (count(needsRestart))
    {
        return "Restart to finish";
    }

    const auto isWaiting = [](const ProductStatus& s)
    {
        return s.kind == K::Waiting;
    };

    if (count(isWaiting))
    {
        return "Waiting";
    }

    const auto isUnchecked = [](const ProductStatus& s)
    {
        return s.state == "Not checked";
    };

    return count(isUnchecked) ? "Not checked yet" : "Everything is up to date";
}

} // namespace updraft::legacy
