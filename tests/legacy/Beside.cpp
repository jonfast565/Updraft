#include "Beside.h"

#include "End.h"
#include "Pipe.h"
#include "updraft/legacy/FarScreen.h"
#include "updraft/legacy/ScreenServer.h"

#include <cstring>
#include <thread>

using namespace updraft;

std::optional<legacy::FarScreen::Helper> Beside::start()
{
    if (nobody)
    {
        return std::nullopt;
    }

    ++started;
    pipe = std::make_shared<Pipe>();

    auto work = [this, line = std::make_shared<End>(pipe, 1)]
    {
        legacy::ScreenServer(*line, real, memory.data(), memory.size()).run();
    };

    helper = std::thread(std::move(work));

    return legacy::FarScreen::Helper
    {
        std::make_unique<End>(pipe, 0),
        memory.data(),
        memory.size()
    };
}
