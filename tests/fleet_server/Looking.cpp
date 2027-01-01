#include "Looking.h"

using namespace updraft;

discover::Seeker::Ask Looking::seek()
{
    return [this](const discover::Question& question, const discover::Seeker::Enough& enough,
                  const discover::Seeker::Stop& stop)
    {
        discover::Seeker::Options options;
        options.port = std::uint16_t(s->server().findPort());
        options.onlySelf = true;
        options.wait = std::chrono::milliseconds(700);

        return discover::Seeker(options).ask(question, enough, stop);
    };
}
