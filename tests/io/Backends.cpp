#include "Backends.h"

#include "Backend.h"
#include "CurlBackend.h"

namespace updraft::test::httpcases
{

std::vector<std::string> Backends::names()
{
    return { "curl" };
}

std::unique_ptr<Backend> Backends::make(const std::string&)
{
    return std::make_unique<CurlBackend>();
}

} // namespace updraft::test::httpcases
