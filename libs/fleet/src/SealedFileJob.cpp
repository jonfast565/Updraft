#include "updraft/fleet/SealedFileJob.h"

namespace updraft::fleet
{

std::optional<FileJob> SealedFileJob::open(const Command& c, const Open& with, std::string* why)
{
    const auto one = with(about(c), c.fileJob.sealed);

    if (!one.text)
    {
        if (why)
        {
            *why = one.mine ? "it does not belong to this command, or was changed" : "it is sealed to other keys";
        }

        return std::nullopt;
    }

    FileJob job = c.fileJob;

    return job.readLetter(*one.text, why) ? std::optional(std::move(job)) : std::nullopt;
}

std::string SealedFileJob::openIn(Command* c, const std::string& system, const Open& with, std::string* why)
{
    const auto here = [&system](const std::string& place)
    {
        return files::Places::path(place, system);
    };

    return openIn(c, files::Places::Find(here), with, why);
}

std::string SealedFileJob::openIn(Command* c, const files::Places::Find& places, const Open& with, std::string* why)
{
    if (c->action != CommandAction::FileJob)
    {
        return {};
    }

    bool opened = false;

    const auto openLetter = [&](std::string_view about, std::string_view letter)
    {
        auto one = with(about, letter);

        opened = one.text.has_value();
        return one;
    };

    auto job = open(*c, openLetter, why);

    if (!job)
    {
        return opened ? "file-job" : "sealed-key";
    }

    const auto here = job->op.filled(places);

    if (!here || !here->problem().empty())
    {
        return here ? "file-job" : "no-place";
    }

    job->op = *here;
    c->fileJob = std::move(*job);
    return {};
}

} // namespace updraft::fleet
