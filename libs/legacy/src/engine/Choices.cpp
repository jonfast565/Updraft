#include "Choices.h"

#include "Offer.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Later.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/State.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/ProductPolicy.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace updraft::legacy
{

using base::Text;

Choices::Choices(Common& common, OfferFinder& offerFinder)
    : m_common(common),
      m_offerFinder(offerFinder)
{}

bool Choices::pause(bool paused, std::string* why)
{
    State next = m_common.state;
    next.paused = paused;

    return m_common.save(std::move(next), why);
}

bool Choices::skip(const std::string& product, std::string* why)
{
    if (!m_offerFinder.known(product, why))
    {
        return false;
    }

    const Offer& offer = m_common.offers[product];

    if (offer.kind != Offer::Kind::Ready && offer.kind != Offer::Kind::Waiting)
    {
        *why = "There is nothing to skip";

        return false;
    }

    State next = m_common.state;
    next.products[product].skipped = offer.version;

    next.products[product].later.reset();
    return m_common.save(std::move(next), why);
}

bool Choices::offerAgain(const std::string& product, std::string* why)
{
    if (!m_common.config.product(product))
    {
        *why = product + " is not in the settings";

        return false;
    }

    State next = m_common.state;

    next.products[product].skipped.reset();
    return m_common.save(std::move(next), why);
}

std::optional<base::TimePoint> Choices::laterTime(const std::string& text, base::TimePoint now, std::string* why)
{
    std::string iso = Text::trimmed(text);

    if (const std::size_t space = iso.find(' '); space != std::string::npos)
    {
        iso[space] = 'T';
    }

    const auto at = iso.size() == 16 ? InstallSchedule::parseTime(iso) : std::nullopt;
    if (!at)
    {
        *why = "Write it like 2026-12-20 02:00";
    }
    else if (*at <= now)
    {
        *why = "That time has passed";
    }
    else if (*at > now + std::chrono::hours(24 * 366))
    {
        *why = "That is more than a year away";
    }
    else
    {
        return at;
    }

    return std::nullopt;
}

bool Choices::later(const std::string& product, const std::string& when, std::string* why)
{
    if (!m_offerFinder.known(product, why))
    {
        return false;
    }

    const Offer& offer = m_common.offers[product];

    if (offer.kind != Offer::Kind::Ready && offer.kind != Offer::Kind::Waiting)
    {
        *why = "There is nothing to install";

        return false;
    }

    if (offer.attended())
    {
        *why = "It asks questions: install it while somebody is here";

        return false;
    }

    Later later
    {
        *offer.version,
        {}
    };

    if (when == "window")
    {
        const Product& otherProduct = *m_common.config.product(product);
        if (otherProduct.schedule.empty() && m_common.config.schedule.empty() && !m_common.config.window.enabled)
        {
            *why = "The settings have no maintenance_window or install_schedule";

            return false;
        }
    }
    else
    {
        later.at = laterTime(when, m_common.host.now(), why);

        if (!later.at)
        {
            return false;
        }
    }

    State next = m_common.state;
    next.products[product].later = later;

    next.products[product].skipped.reset();
    return m_common.save(std::move(next), why);
}

bool Choices::setChannel(const std::string& product, const std::string& channel, std::string* why)
{
    if (!m_offerFinder.known(product, why))
    {
        return false;
    }

    const ProductPolicy* policy = m_common.policy->product(product);
    if (!policy || !policy->channels.count(channel))
    {
        *why = "There is no channel \"" + channel + "\"";

        return false;
    }

    State next = m_common.state;
    next.products[product].channel = channel;

    next.products[product].later.reset();

    if (!m_common.save(std::move(next), why))
    {
        return false;
    }

    const auto hasName = [&](const Product& x)
    {
        return x.name == product;
    };

    Product& found = *std::find_if(m_common.config.products.begin(), m_common.config.products.end(), hasName);
    found.channel = channel;

    m_common.offers[product] = m_offerFinder.offerFor(*m_common.policy, found);
    m_offerFinder.noteOffers();
    return true;
}

} // namespace updraft::legacy
