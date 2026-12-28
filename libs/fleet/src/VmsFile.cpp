// Apart from Vms.cpp, which the clients for old systems use too: they have no base::Fs.
#include "updraft/fleet/VmsFile.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet/Vms.h"

namespace updraft::fleet
{

using base::Json;

bool VmsFile::read(const std::string& path, Vms* out, std::string* why)
{
    const auto text = base::Fs::readFile(path, kMaxBytes, why);

    return text && parse(*text, out, why);
}

bool VmsFile::parse(std::string_view json, Vms* out, std::string* why)
{
    const auto doc = Json::parse(json, why);

    return doc && Vms::read(doc->isObject() ? (*doc)["vms"] : *doc, out, why);
}

std::string VmsFile::text(const Vms& v)
{
    return Json().set("vms", Vms::toJson(v)).dump(2) + "\n";
}

} // namespace updraft::fleet
