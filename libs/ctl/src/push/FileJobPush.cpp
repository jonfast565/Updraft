#include "FileJobPush.h"

#include "fleet/FleetApi.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/file_post/FilePost.h"
#include "updraft/files/Names.h"
#include "updraft/files/Parcel.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/keys/ApprovalKey.h"

#include <filesystem>
#include <iostream>

using updraft::file_post::FilePost;
using updraft::files::Operation;
using updraft::files::Parcel;
using Kind = Operation::Kind;

const std::vector<FileJobPush::Way>& FileJobPush::ways()
{
    static const std::vector<Way> all
    {
        {
            "send",
            Kind::Send,
            true
        },
        {
            "get",
            Kind::Get,
            false
        },
        {
            "copy",
            Kind::Copy,
            true
        },
        {
            "move",
            Kind::Move,
            true
        },
        {
            "make-folder",
            Kind::MakeFolder,
            false
        },
        {
            "rename",
            Kind::Rename,
            true
        },
        {
            "delete",
            Kind::Delete,
            false
        }
    };

    return all;
}

bool FileJobPush::read()
{
    const Way* way = nullptr;

    for (const Way& one : ways())
    {
        if (m_p.isSet(one.option) && way)
        {
            return wrong(
                "one command does one thing: --send, --get, --copy, --move, --make-folder, --rename or --delete");
        }

        way = m_p.isSet(one.option) ? &one : way;
    }

    if (!way || m_p.isSet("to") != way->takesTo)
    {
        return wrong(
            "file-job needs --send FILE ... --to FOLDER, --get PATH ..., --copy PATH ... --to FOLDER, --move PATH ... "
            "--to FOLDER, --make-folder PATH, --rename PATH --to NAME or --delete PATH ...");
    }

    m_job.op.kind = way->kind;
    m_job.op.to = m_p.value("to");
    m_job.op.replace = m_p.isSet("replace");
    m_job.op.paths = m_p.values(way->option);
    m_job.back = way->kind == Kind::Get;

    if (!sends())
    {
        return true;
    }

    if (m_p.isSet("dry-run"))
    {
        return wrong("--dry-run sends nothing, and a command that sends files needs them on the server first");
    }

    m_mine.clear();

    for (std::string& path : m_job.op.paths)
    {
        std::error_code ec;
        const auto whole = std::filesystem::canonical(updraft::base::Fs::path(path), ec);

        if (ec)
        {
            return wrong(path + ": " + ec.message());
        }

        m_mine.push_back(updraft::base::Fs::utf8(whole));
        path = updraft::files::Names::last(m_mine.back());
    }

    // until they are there: what the command will name has this form
    m_job.parcel = std::string(updraft::fleet::FileJob::kParcelName, '0');
    m_job.key = std::string(Parcel::kKey, '\0');
    m_job.size = Parcel::pack({}).locked();
    return true;
}

updraft::fleet::BuiltCommand FileJobPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildFileJob(m_job, frame.target, frame.now, frame.last, frame.minutes);
}

std::string FileJobPush::bring()
{
    if (!sends())
    {
        return {};
    }

    const FilePost::Host host
    {
        [](const updraft::files::Progress& p)
        {
            if (p.counted && p.ofBytes > 0)
            {
                std::cerr << "\r" << p.bytes * 100 / p.ofBytes << " % of "
                          << updraft::base::Text::bytesIec(double(p.ofBytes)) << " "
                          << std::flush;
            }
        },
        {}
    };

    const auto left = FilePost({ m_p.value("server"), FleetApi::tokenFor(m_p.value("server")) }, host).leave(m_mine);

    std::cerr << "\n";

    if (!left.ok())
    {
        return left.error().message;
    }

    m_job.parcel = left->parcel;
    m_job.key = left->key;
    m_job.size = left->size;
    m_brought = true;
    return {};
}

void FileJobPush::takeBack()
{
    if (m_brought)
    {
        FilePost({ m_p.value("server"), FleetApi::tokenFor(m_p.value("server")) }).drop(m_job.parcel);
    }
}

void FileJobPush::sayNext(const std::string& id, const Frame& frame, std::ostream& say) const
{
    say << "how it goes: updraftctl fleet results --server " << shownServer() << " " << id << "\n";

    if (m_job.back)
    {
        say << "then save them: updraftctl fleet files --server " << shownServer() << " --command " << id
            << (frame.target.machines.size() == 1 ? " --machine " + frame.target.machines[0] : "")
            << (updraft::keys::ApprovalKey::available({}) ? "" : " --key FILE") << " --out FOLDER\n";
    }
}
