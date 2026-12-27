#include "FetchReader.h"

#include "CommandField.h"
#include "ScriptReader.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/Fetch.h"

#include <cctype>

namespace updraft::fleet
{

bool FetchReader::read(const base::Json& o, Command* c, std::string* why)
{
    const bool fetch = c->action == CommandAction::Fetch;

    if (!o.contains("fetch"))
    {
        return !fetch || ScriptReader::refuse(why, "fetch needs a file");
    }

    if (!fetch)
    {
        return ScriptReader::refuse(why, "fetch belongs to the fetch action");
    }

    const base::Json& json = o["fetch"];

    if (!json.isObject())
    {
        return ScriptReader::refuse(why, "fetch must be an object");
    }

    Fetch& out = c->fetch;
    out.name = json["name"].asString();
    out.url = json["url"].asString();
    out.sha256 = json["sha256"].asString();
    const auto size = json["size"].integer();

    if (!json["name"].isString() || !Fetch::validName(out.name))
    {
        return ScriptReader::refuse(why, "fetch.name must be a plain file name");
    }

    if (!json["url"].isString() || !Fetch::validUrl(out.url))
    {
        return ScriptReader::refuse(why, "fetch.url must be https (or http to this machine), without credentials");
    }

    if (!json["sha256"].isString() || out.sha256.size() != 64 || !CommandField::hex(out.sha256))
    {
        return ScriptReader::refuse(why, "fetch.sha256 must be 64 lower-case hex digits");
    }

    if (!size || *size < 1 || *size > Fetch::kMaxSize)
    {
        return ScriptReader::refuse(why, "fetch.size must be 1 byte to 64 GiB");
    }

    out.size = *size;
    return true;
}

} // namespace updraft::fleet
