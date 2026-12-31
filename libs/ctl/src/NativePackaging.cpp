#include "NativePackaging.h"

#include "LinuxPackageCommand.h"
#include "PackageScript.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/LegacyDigest.h"
#include "updraft/base/Text.h"

int cmdDeb(const std::vector<std::string>& args)
{
    return LinuxPackageCommand(false).run(args);
}

int cmdRpm(const std::vector<std::string>& args)
{
    return LinuxPackageCommand(true).run(args);
}
