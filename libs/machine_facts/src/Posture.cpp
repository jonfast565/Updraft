#include "updraft/machine_facts/Posture.h"

#include <chrono>
#ifdef __HAIKU__
#include <OS.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#include <sys/time.h>
#endif

namespace updraft::agent
{

using base::TimePoint;

base::Json Posture::toJson(TimePoint now) const
{
    base::Json out = base::Json::Object{};

    const auto put = [&](const std::string& key, const PostureFact& f)
    {
        out.set(key, f.known() ? f.value : base::Json("unknown"));

        if (!f.known())
        {
            out.set(key + ".reason", f.reason.empty() ? std::string("failed") : f.reason);
        }
    };

    for (const auto& [key, fact] : facts)
    {
        put(key, fact);
    }

    const auto age = bootedAt ? std::chrono::duration_cast<std::chrono::seconds>(now - *bootedAt).count() : -1;

    put("os.last_boot",
        age >= 0 ? PostureFact::of(double(age)) : PostureFact::unknown("failed")); // < 0: the clock was set back
    return out;
}

} // namespace updraft::agent
