// +--------------------------------------------------------------------------------------------------+
// | File:        StepBack.h                                                                          |
// | Description: A person's word that machines may go back from one version of a product, or an      |
// |              older one, to exactly another.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/CarriedStepBack.h"
#include "updraft/model/Export.h"
#include "updraft/model/Trust.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// A person's word that machines may go back from one version of a product, or an older one, to exactly another. It
// travels in the policy ("step_backs"), signed by itself (DocumentKind::StepBack, right `policy`, people only), so the
// policy around it may be signed by a server.
struct UPDRAFT_MODEL_EXPORT StepBack
{
    static constexpr std::size_t kMaxBytes = 1024;
    static constexpr int kMaxDays = 90; // it ends by itself, so that nobody can bring it out again much later

    std::string product;
    // as the policy writes them: semver, or a package manager's own
    std::string from;
    std::string to;
    base::TimePoint issued{};
    base::TimePoint until{};

    std::string dump() const;
    static std::optional<StepBack> parse(std::string_view json, std::string* why);
    // Made and signed at once; nothing, with the reason, when it would not be valid. `secretKey`: a person's.
    static std::optional<CarriedStepBack> sign(StepBack what, std::string_view secretKey, std::string* why);

    static bool validVersion(const base::Json& v);
};

} // namespace updraft
