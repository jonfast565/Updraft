#include "updraft/publish/WayBack.h"

#include "updraft/publish/PolicyEditor.h"

#include <chrono>
#include <optional>
#include <set>

namespace updraft::publish {

using base::Json;
using base::Version;

std::vector<std::string> WayBack::targets(std::string_view policy, const PolicyChanges &changes, const std::string &product, const std::string &version)
{
    auto editor = PolicyEditor::parse(policy);
    const auto from = Version::parse(version);
    if (!editor || !from || !changes.apply(&*editor).empty()) return {};
    const auto after = Policy::fromJson(editor->json());
    const ProductPolicy *p = after ? after->product(product) : nullptr;
    if (!p) return {};
    std::set<std::string> out;
    const auto may = [&](const Version &v) { if (v < *from && !p->isRecalled(v)) out.insert(v.toString()); };
    for (const auto &[name, channel] : p->channels) {
        may(channel.version);
        if (channel.previous) may(*channel.previous);   // where machines outside the rollout go
    }
    return {out.begin(), out.end()};
}

std::string WayBack::allow(const std::string &product, const std::string &from, const std::vector<std::string> &to, std::string_view secretKey, const Trust &trust,
                           base::TimePoint now, PolicyChanges *changes, int days)
{
    PolicyChanges next = *changes;
    const base::TimePoint issued = std::chrono::floor<std::chrono::seconds>(now);
    for (const std::string &version : to) {
        std::string why;
        const auto made = StepBack::sign({product, from, version, issued, issued + std::chrono::hours(24 * days)}, secretKey, &why);
        if (!made) return why;
        if (why = trust.vouched(DocumentKind::StepBack, Right::kPolicy, made->document, made->signatures, now); !why.empty()) return why;
        next.add(Json().set("do", "step-back").set("document", made->document).set("signatures", made->signatures));
    }
    *changes = std::move(next);
    return {};
}

} // namespace updraft::publish
