#include "updraft/publish/WayBack.h"

#include "updraft/base/Text.h"
#include "updraft/model/Policy.h"
#include "updraft/publish/PolicyEditor.h"

#include <chrono>
#include <optional>

namespace updraft::publish
{

using base::Json;
using base::Version;

std::vector<std::string> WayBack::targets(std::string_view policy, const PolicyChanges& changes,
                                          const std::string& product, const std::string& version)
{
    std::vector<std::string> out;

    for (const auto& [to, channels] : ways(policy, changes, product, version))
    {
        out.push_back(to);
    }

    return out;
}

std::string WayBack::said(std::string_view policy, const PolicyChanges& changes, const std::string& product,
                          const std::string& version)
{
    std::vector<std::string> out;

    for (const auto& [to, channels] : ways(policy, changes, product, version))
    {
        out.push_back(to + " (" + base::Text::join(channels, ", ") + ")");
    }

    return base::Text::join(out, " or ");
}

std::map<std::string, std::vector<std::string>> WayBack::ways(std::string_view policy, const PolicyChanges& changes,
                                                              const std::string& product, const std::string& version)
{
    auto editor = PolicyEditor::parse(policy);
    const auto from = Version::parse(version);

    if (!editor || !from || !changes.apply(&*editor).empty())
    {
        return {};
    }

    const auto after = Policy::fromJson(editor->json());
    const ProductPolicy* productPolicy = after ? after->product(product) : nullptr;

    if (!productPolicy)
    {
        return {};
    }

    std::map<std::string, std::vector<std::string>> out;

    const auto may = [&](const Version& v, const std::string& channel)
    {
        if (!(v < *from) || productPolicy->isRecalled(v))
        {
            return;
        }

        auto& channels = out[v.toString()];
        if (channels.empty() || channels.back() != channel)
        {
            channels.push_back(channel);
        }
    };

    for (const auto& [name, channel] : productPolicy->channels)
    {
        may(channel.version, name);

        if (channel.previous)
        {
            may(*channel.previous, name); // where machines outside the rollout go
        }
    }

    return out;
}

std::string WayBack::allow(const std::string& product, const std::string& from, const std::vector<std::string>& to,
                           std::string_view secretKey, const Trust& trust, base::TimePoint now, PolicyChanges* changes,
                           int days)
{
    const auto written = [](const std::string& v)
    {
        const auto release = Version::parse(v);

        return release ? release->toString() : v;
    };

    PolicyChanges next = *changes;

    const base::TimePoint issued = std::chrono::floor<std::chrono::seconds>(now);
    for (const std::string& version : to)
    {
        std::string why;
        const auto made =
            StepBack::sign({ product, written(from), written(version), issued, issued + std::chrono::hours(24 * days) },
                           secretKey, &why);

        if (!made)
        {
            return why;
        }

        if (why = trust.vouched(DocumentKind::StepBack, Right::kPolicy, made->document, made->signatures, now);
            !why.empty())
        {
            return why;
        }

        next.add(Json().set("do", "step-back").set("document", made->document).set("signatures", made->signatures));
    }

    *changes = std::move(next);

    return {};
}

} // namespace updraft::publish
