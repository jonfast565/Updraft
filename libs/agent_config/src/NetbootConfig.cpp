#include "updraft/agent_config/NetbootConfig.h"

#include "NetbootReader.h"
#include "updraft/base/Fs.h"
#include "updraft/certs/Certificate.h"

#include <cctype>

namespace updraft::agent
{

using base::Json;

bool NetbootConfig::read(const Json& o, const std::string& stateDir, NetbootConfig* out, std::string* why)
{
    NetbootConfig config;
    config.workDir = NetbootReader::str(o["work_dir"], stateDir + "-netboot");
    config.enabled = o["enabled"].isBool() && o["enabled"].asBool();

    if (!o.isObject())
    {
        return NetbootReader::refuse(why, "netboot must be an object");
    }

    if (!config.enabled)
    {
        // nothing else matters while it is off, but nothing else is taken either
        *out = config;

        return true;
    }

    if (!base::Fs::isAbsolute(config.workDir) || config.workDir == stateDir)
    {
        return NetbootReader::refuse(why, "netboot.work_dir must be an absolute path outside state_dir");
    }

    if (!NetbootReader(o, &config, why).read())
    {
        return false;
    }

    *out = config;

    return true;
}

} // namespace updraft::agent
