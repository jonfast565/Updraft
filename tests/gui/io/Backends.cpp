#include "../../io/Backends.h"

#include "../../io/Backend.h"
#include "CurlOnQtBackend.h"
#include "QtBackend.h"
#include "updraft/io/Timer.h"

#include <cstring>

namespace updraft::test::httpcases
{

std::vector<std::string> Backends::names()
{
    return { "qt", "curl-on-qt" };
}

std::unique_ptr<Backend> Backends::make(const std::string& name)
{
    if (name == "qt")
    {
        return std::make_unique<QtBackend>();
    }

    return std::make_unique<CurlOnQtBackend>();
}

} // namespace updraft::test::httpcases
