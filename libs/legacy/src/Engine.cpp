// +--------------------------------------------------------------------------------------------------+
// | File:        Engine.cpp                                                                          |
// | Description: Check, verify, copy, run, remember: one step after the other, on the caller's       |
// |              thread.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#include "updraft/legacy/Engine.h"

#include "engine/ClientEngine.h"

namespace updraft::legacy
{

std::unique_ptr<Engine> Engine::make(Host& host, Config config, std::string folder)
{
    return std::make_unique<ClientEngine>(host, std::move(config), std::move(folder));
}

const base::Version& Engine::version()
{
    return Common::version();
}

std::string Engine::when(base::TimePoint t)
{
    return Common::when(t);
}

std::optional<base::TimePoint> Engine::laterTime(const std::string& text, base::TimePoint now, std::string* why)
{
    return Choices::laterTime(text, now, why);
}

std::string Engine::headline(const std::vector<ProductStatus>& all)
{
    return StatusWords::headline(all);
}

} // namespace updraft::legacy
