#include "FileSource.h"

#include "updraft/base/Place.h"

namespace updraft::uds
{

using base::Place;

std::string FileSource::doubtAbout(const std::string& path) const
{
    return Place::guarded() ? doubted(path) : std::string();
}

} // namespace updraft::uds
