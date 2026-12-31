#include "FileSource.h"

#include "../Place.h"

namespace updraft::uds
{

std::string FileSource::doubtAbout(const std::string& path) const
{
    return Place::guarded() ? doubted(path) : std::string();
}

} // namespace updraft::uds
