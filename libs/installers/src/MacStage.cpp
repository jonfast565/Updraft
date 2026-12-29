#include "MacStage.h"

#include "updraft/base/Fs.h"
#include "updraft/mac_apps/Tool.h"

#include <filesystem>
#include <fstream>

namespace updraft::installers
{

using base::Fs;
namespace fs = std::filesystem;

std::string MacStage::install(const std::string& root)
{
    if (!m_layout.bundle.empty())
    {
        const std::string into = root + m_layout.folder;

        if (!Fs::makeDirs(into))
        {
            return "cannot create " + into;
        }

        base::Process::Options options;
        options.cancelled = m_job.cancelled;

        // An application's signature covers more than the bytes of its files
        return mac_apps::Tool::run(
            "/usr/bin/ditto",
            { "--noqtn", m_layout.bundle, into + "/" + Fs::utf8(Fs::path(m_layout.bundle).filename()) },
            "the application cannot be copied", options);
    }

    if (std::string why = copyTo(root + m_layout.folder); !why.empty() || m_layout.offer != Layout::Offer::Terminal)
    {
        return why;
    }

    const std::string commands = root + "/usr/local/bin";
    const std::string name = Fs::utf8(Fs::path(m_layout.starts).filename());

    return Fs::makeDirs(commands) ? put(PackedFile::link(name, m_layout.folder + "/" + m_layout.starts), commands)
                                  : "cannot create " + commands;
}

std::string MacStage::copyTo(const std::string& folder)
{
    if (!Fs::makeDirs(folder))
    {
        return "cannot create " + folder;
    }

    std::vector<PackedFile> files = m_layout.files;

    PackedFile::sort(&files);

    for (const PackedFile& file : files)
    {
        if (std::string why = put(file, folder); !why.empty())
        {
            return why;
        }
    }

    return {};
}

std::string MacStage::put(const PackedFile& file, const std::string& to)
{
    const std::string path = to + "/" + file.path;
    std::error_code ec;

    if (m_job.stopped())
    {
        return "cancelled";
    }

    if (file.in(PackedFile::Kind::Link))
    {
        fs::create_symlink(Fs::path(file.target), Fs::path(path), ec);
        return ec ? "cannot make the link " + file.path : std::string();
    }

    if (file.in(PackedFile::Kind::Folder))
    {
        return Fs::makeDirs(path) ? std::string() : "cannot create " + path;
    }

    if (std::string why = write(file, path); !why.empty())
    {
        return why;
    }

    fs::permissions(Fs::path(path), fs::perms(file.mode), ec);
    return ec ? "cannot give " + file.path + " its rights" : std::string();
}

std::string MacStage::write(const PackedFile& file, const std::string& to)
{
    std::ofstream out(Fs::path(to), std::ios::binary | std::ios::trunc);
    const std::int64_t total = PackedFile::total(m_layout.files);

    const auto keep = [&](std::string_view part)
    {
        out.write(part.data(), std::streamsize(part.size()));
        m_done += std::int64_t(part.size());

        if (m_job.progress)
        {
            m_job.progress(m_done, total);
        }

        return bool(out) && !m_job.stopped();
    };

    std::string why = file.read(keep);

    out.close();

    if (m_job.stopped())
    {
        return "cancelled";
    }

    return out ? why : "cannot write " + to;
}

} // namespace updraft::installers
