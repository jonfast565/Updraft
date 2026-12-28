#include "updraft/legacy/JoinFile.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/settings/SettingsEdit.h"

namespace updraft::legacy
{

using base::Json;

JoinFile JoinFile::read(std::string_view text)
{
    const auto o = text.size() > settings::SettingsEdit::kMaxBytes ? std::nullopt : Json::parse(text);

    if (const std::string why = OwnFile::joinProblem(o.value_or(Json())); !why.empty())
    {
        return { why, {}, {} };
    }

    const auto root = base::Crypto::fromBase64Up((*o)["root_certificate"].asString(), 8192);

    if (!root)
    {
        return { "There is no fleet in that file.", {}, {} };
    }

    JoinFile out;
    out.server = (*o)["report"]["url"].asString();

    for (const char c : base::Crypto::sha256Hex(*root))
    {
        out.fingerprint += (out.fingerprint.size() % 5 == 4 ? " " : "") + std::string(1, c);
    }

    return out;
}

} // namespace updraft::legacy
