#include "updraft/legacy/PostShelf.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/SealedPost.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Crypto;
using base::Json;

// A server that doesn't know this machine now may do so again later: that is no answer about the files.
files::Shelf::Answer PostShelf::ask(const std::string& what, const Json& body) const
{
    int status = 0;
    Json answer;

    if (!m_post(m_command + what, body, &status, &answer).empty() || status == 401 || status == 403)
    {
        return {};
    }

    Answer out;

    out.status = status;
    out.bytes = Crypto::fromBase64Up(answer["bytes"].asString(), SealedPost::kMaxBytes).value_or("");
    out.have = std::uint64_t(std::max<std::int64_t>(0, answer["have"].asInt()));

    return out;
}

void PostShelf::get(std::uint64_t chunk, std::size_t count, Done done)
{
    done(ask("/get/" + std::to_string(chunk) + "/" + std::to_string(count), Json::Object{}));
}

void PostShelf::begin(std::uint64_t size, const std::string& letter, Done done)
{
    done(ask("/begin", Json().set("size", std::int64_t(size)).set("letter", Crypto::toBase64(letter))));
}

void PostShelf::put(std::uint64_t chunk, std::string bytes, Done done)
{
    done(ask("/put/" + std::to_string(chunk), Json().set("bytes", Crypto::toBase64(bytes))));
}

} // namespace updraft::legacy
