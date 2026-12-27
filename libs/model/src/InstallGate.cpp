#include "updraft/model/InstallGate.h"

#include <chrono>

namespace updraft
{

InstallGate::Result InstallGate::decide(const Inputs& in)
{
    if (in.publisherNext && *in.publisherNext > in.now)
    {
        return { "scheduled", in.publisherNext };
    }

    if (const auto currentApproval = approval(in))
    {
        return *currentApproval;
    }

    return slot(in);
}

// nullopt: go on to the admin's slot or the window
std::optional<InstallGate::Result> InstallGate::approval(const Inputs& in)
{
    if (!in.automatic && !in.approved)
    {
        if (in.forceAfterHours < 0 || !in.since)
        {
            return Result
            {
                "approval",
                {}
            };
        }

        const base::TimePoint start = in.floor && *in.floor > *in.since
                                          ? *in.floor
                                          : *in.since; // the clock starts when the publisher lets it install
        const base::TimePoint deadline = start + std::chrono::hours(in.forceAfterHours);
        if (deadline > in.now)
        {
            return Result
            {
                "approval",
                deadline
            };
        }

        return std::nullopt; // forced
    }

    if (in.approved && in.chosen)
    {
        return *in.chosen > in.now ? Result{ "scheduled", in.chosen } : Result{};
    }

    return std::nullopt;
}

InstallGate::Result InstallGate::slot(const Inputs& in)
{
    if (in.schedule && !in.schedule->empty())
    {
        return in.schedule->allows(in.now) ? Result{} : Result{ "scheduled", in.schedule->nextAllowed(in.now) };
    }

    if (in.window && !in.window->contains(in.now))
    {
        return { "window", in.window->nextStart(in.now) };
    }

    return {};
}

} // namespace updraft
