#include "JournaledFile.h"

#include "updraft/uds/Files.h"

namespace updraft::uds
{

OpOutcome JournaledFile::write(OpEnv& env, const std::string& op, const std::string& path, std::string_view data,
                               int mode)
{
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(op, { path }, path, &existed, &out))
    {
        return out;
    }

    std::string err;
    if (!Files::writeFile(path, data, mode, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    env.logInstall("file", path);
    return {};
}

} // namespace updraft::uds
