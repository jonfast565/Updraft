#include "updraft/fleet/FileJob.h"

#include "updraft/base/Crypto.h"
#include "updraft/files/Names.h"
#include "updraft/files/Parcel.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Crypto;
using base::Json;
using Kind = files::Operation::Kind;

namespace
{

constexpr std::size_t kMaxReaders = 4;

} // namespace

bool FileJob::refuse(std::string* why, const std::string& text)
{
    if (why)
    {
        *why = text;
    }

    return false;
}

bool FileJob::validParcel(std::string_view name)
{
    const auto digit = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    };

    return name.size() == kParcelName && std::ranges::all_of(name, digit);
}

bool FileJob::read(const Json& o, FileJob* out, std::string* why)
{
    for (const auto& [key, value] : o.object())
    {
        if (key != "sealed" && key != "parcel" && key != "size" && key != "back")
        {
            return refuse(why, "file_job: unknown field " + key.substr(0, 40));
        }
    }

    const auto sealed = Crypto::fromBase64Up(o["sealed"].asString(), kMaxLetter * 2);

    if (!o.isObject() || !sealed || sealed->empty())
    {
        return refuse(why, "file_job.sealed must be a sealed letter");
    }

    FileJob job;
    job.sealed = *sealed;
    job.parcel = o["parcel"].asString();
    job.size = std::uint64_t(std::max<std::int64_t>(0, o["size"].integer().value_or(0)));
    job.back = o["back"].asBool();

    const bool sends = o.contains("parcel") || o.contains("size");

    if (sends && (!validParcel(job.parcel) || !files::Parcel::possible(job.size)))
    {
        return refuse(why, "file_job.parcel and size must name a parcel of the server");
    }

    if ((o.contains("back") && !job.back) || (job.back && sends))
    {
        return refuse(why, "file_job.back must be true, and goes with no parcel");
    }

    *out = std::move(job);

    return true;
}

Json FileJob::toJson(const FileJob& job)
{
    Json out = Json().set("sealed", Crypto::toBase64(job.sealed));

    if (!job.parcel.empty())
    {
        out.set("parcel", job.parcel).set("size", std::int64_t(job.size));
    }

    if (job.back)
    {
        out.set("back", true);
    }

    return out;
}

std::string FileJob::letter() const
{
    Json out = Json().set("op", op.toJson());

    if (!key.empty())
    {
        out.set("key", Crypto::toBase64(key));
    }

    if (!readers.empty())
    {
        Json list = Json::Array{};

        for (const std::string& reader : readers)
        {
            list.push(Crypto::toBase64(reader));
        }

        out.set("readers", std::move(list));
    }

    return out.dump();
}

bool FileJob::readLetter(std::string_view text, std::string* why)
{
    const auto json = text.size() <= kMaxLetter ? Json::parse(text) : std::nullopt;

    if (!json || !json->isObject())
    {
        return refuse(why, "it is no file operation");
    }

    for (const auto& [name, value] : json->object())
    {
        if (name != "op" && name != "key" && name != "readers")
        {
            return refuse(why, "unknown field " + name.substr(0, 40));
        }
    }

    std::string problemOfIt;
    const auto operation = files::Operation::readAnywhere((*json)["op"], &problemOfIt);

    if (!operation)
    {
        return refuse(why, problemOfIt);
    }

    op = *operation;
    key = Crypto::fromBase64((*json)["key"].asString(), files::Parcel::kKey).value_or("");
    readers.clear();

    for (const Json& reader : (*json)["readers"].array())
    {
        readers.push_back(Crypto::fromBase64(reader.asString(), Crypto::kPublicKeyBytes).value_or(""));
    }

    problemOfIt = problem();
    return problemOfIt.empty() || refuse(why, problemOfIt);
}

std::string FileJob::problem() const
{
    const bool sends = op.kind == Kind::Send;
    const bool gets = op.kind == Kind::Get;

    if (sends == parcel.empty() || sends != (key.size() == files::Parcel::kKey))
    {
        return sends ? "the files that are sent are missing" : "files go along that are not sent";
    }

    if (gets != back || gets == readers.empty() || readers.size() > kMaxReaders ||
        std::ranges::find(readers, "") != readers.end())
    {
        return "it doesn't say who gets the files";
    }

    return {};
}

Json FileJob::shown() const
{
    Json out = toJson(*this);
    Json all = Json::Object{};

    for (const auto& [name, value] : out.object())
    {
        if (name != "sealed")
        {
            all.set(name, value);
        }
    }

    for (const auto& [name, value] : op.toJson().object())
    {
        all.set(name, value);
    }

    return all;
}

std::string FileJob::describe() const
{
    static constexpr const char* kVerbs[]{ "Get", "Send", "Copy", "Move", "Make the folder", "Rename", "Delete" };

    if (op.paths.empty())
    {
        return back ? "Get files" : parcel.empty() ? "Change files" : "Send files"; // nobody has opened it here
    }

    std::string text = std::string(kVerbs[std::size_t(op.kind)]) + " " + op.paths.front();

    if (op.paths.size() > 1)
    {
        text += " and " + std::to_string(op.paths.size() - 1) + " more";
    }

    return op.to.empty() ? text : text + " to " + op.to;
}

} // namespace updraft::fleet
