#include "Record.h"

#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/stuffit/Charset.h"

#include <optional>

namespace updraft::legacy
{

using base::Version;

Record::Record(Common& common)
    : m_common(common)
{}

void Record::tellEnd(const Product& product, const Attempt& a, const std::string& from)
{
    if (!m_common.membership || !m_common.config.report.state ||
        (a.result != Attempt::Result::Installed && a.result != Attempt::Result::Failed))
    {
        return;
    }

    const bool ok = a.result == Attempt::Result::Installed;
    const auto older = Version::parse(from);
    base::Json json = base::Json()
                          .set("machine", m_common.scopeId())
                          .set("platform", m_common.host.platform())
                          .set("agent", Common::version().toString())
                          .set("product", product.name)
                          .set("from", from);

    json.set("version", a.version.toString())
        .set("channel", product.channel)
        .set("kind", from.empty() ? "install" : "update")
        .set("automatic", m_common.automatic);
    json.set("outcome", ok ? "succeeded" : "failed")
        .set("rollback", older && *older > a.version)
        .set("ts", base::Time::toIso(a.at));

    if (!ok)
    {
        json.set("error_code", "install");
    }

    m_common.state.report(json.dump());
}

// What is installed of this client is what runs, whatever was meant to be there by now.
void Record::settleSelf(const Product& product)
{
    ProductState& state = m_common.state.products[product.name];
    std::string why;
    const bool missed = state.last.result == Attempt::Result::Started ||
                        (state.last.result == Attempt::Result::Installed && state.last.version != Common::version());

    if (state.installed == Common::version() && !missed)
    {
        return;
    }

    if (state.installed != Common::version())
    {
        state.installedAt.reset();
    }

    state.installed = Common::version();

    if (missed && state.last.version != Common::version())
    {
        remember(product, Attempt::Result::Failed, state.last.version, "The new version was not installed", &why);
    }
    else
    {
        remember(product, Attempt::Result::Installed, Common::version(), {}, &why);
    }
}

bool Record::remember(const Product& product, Attempt::Result result, const Version& version,
                      const std::string& message, std::string* why)
{
    ProductState& state = m_common.state.products[product.name];
    const std::string from = state.installed ? state.installed->toString() : std::string();

    state.last =
    {
        result, version, m_common.host.now(), Charset::toUtf8(message, m_common.host.charset())
    }; // it may be the system's own words

    if (result == Attempt::Result::Installed)
    {
        if (state.installed && *state.installed != version)
        {
            state.previous = state.installed;
        }

        state.installed = version;
        state.installedAt = m_common.host.now();
        state.skipped = state.skipped == version ? std::nullopt : state.skipped;
    }

    if (state.later && state.later->version == version)
    {
        state.later.reset();
    }

    if (result != Attempt::Result::Started)
    {
        m_common.state.ended(product.name, state.last);
    }

    tellEnd(product, state.last, from);
    return m_common.file.save(m_common.state, why);
}

bool Record::finished(const Product& product, const Offer& offer, bool restart, const std::string& failed,
                      std::string* why)
{
    std::string unsaved;
    if (!failed.empty())
    {
        *why = remember(product, Attempt::Result::Failed, *offer.version, failed, &unsaved) ? failed : unsaved;

        return false;
    }

    if (restart)
    {
        m_common.state.products[product.name].restartAsked = m_common.host.now();
    }

    m_common.state.products[product.name].installer.clear();

    m_common.offers[product.name] =
    {
        Offer::Kind::Current,
        {},
        {},
        {}
    };

    return remember(product, Attempt::Result::Installed, *offer.version, {}, why);
}

} // namespace updraft::legacy
