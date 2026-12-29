#include "updraft/installers/SetupWriter.h"

#include "PackedStream.h"
#include "SetupBrand.h"
#include "SetupProgram.h"
#include "WindowsNames.h"

#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/plain_setup/SetupList.h"
#include "updraft/plain_setup/SetupPayload.h"

#include <filesystem>
#include <fstream>

namespace updraft::installers
{

using base::Fs;
using base::Text;
using plain_setup::SetupList;
using plain_setup::SetupPayload;

SetupList SetupWriter::listOf(const Layout& layout, std::vector<PackedFile> files)
{
    constexpr std::string_view kProgramFiles = "c:\\program files\\";
    SetupList list;
    list.id = layout.id;
    list.name = layout.name;
    list.version = layout.version;
    list.publisher = layout.publisher;
    list.system = layout.platform;
    list.folder = Text::replaceAll(layout.folder, "/", "\\");
    list.starts = layout.starts;
    list.offer = layout.offer == Layout::Offer::Menu       ? SetupList::Offer::Menu
                 : layout.offer == Layout::Offer::Terminal ? SetupList::Offer::Path
                                                           : SetupList::Offer::Nowhere;

    if (Text::lower(list.folder).starts_with(kProgramFiles))
    {
        list.folder = std::string(SetupList::kProgramFiles) + list.folder.substr(kProgramFiles.size() - 1);
    }

    for (const PackedFile& file : files)
    {
        list.files.push_back({ file.path, file.size, file.in(PackedFile::Kind::Folder) });
    }

    return list;
}

std::string SetupWriter::pack(const std::vector<PackedFile>& files, const std::string& to, const Job& job)
{
    PackedStream stream(to, PackedStream::Packing::Gzip);
    const std::int64_t total = PackedFile::total(files);

    const auto put = [&](std::string_view part)
    {
        if (job.progress)
        {
            job.progress(stream.plainSize(), total);
        }

        return !job.stopped() && stream.put(part);
    };

    for (const PackedFile& file : files)
    {
        const std::string why = file.in(PackedFile::Kind::File) ? file.read(put) : std::string();
        if (!why.empty())
        {
            return job.stopped() ? "cancelled" : why;
        }
    }

    return stream.finish() ? "" : "cannot write " + to;
}

std::string SetupWriter::missing()
{
    return updraftPlainSetup().empty() ? "This build of Updraft comes without the setup program" : "";
}

std::string SetupWriter::write(const Layout& layout, const std::string& file, const Job& job)
{
    const std::string why = missing();

    return why.empty() ? write(layout, std::string(updraftPlainSetup()), file, job) : why;
}

std::string SetupWriter::write(const Layout& layout, std::string program, const std::string& file, const Job& job)
{
    std::vector<PackedFile> files = layout.files;

    PackedFile::sort(&files);

    if (std::string why = WindowsNames::problem(files); !why.empty())
    {
        return why;
    }

    const SetupList list = listOf(layout, files);

    if (std::string why = list.problem(); !why.empty())
    {
        return why;
    }

    if (std::string why = SetupBrand::put(layout, &program); !why.empty())
    {
        return why;
    }

    const base::ScratchDir work;
    const std::string packed = work.path() + "/contents";

    if (std::string why = pack(files, packed, job); !why.empty())
    {
        return why;
    }

    const std::string text = list.text();
    std::ofstream out(Fs::path(file), std::ios::binary | std::ios::trunc);
    base::Sha256 hash;
    std::int64_t size = 0;

    hash.add(text);
    out << program << text;

    const auto copy = [&](std::string_view part)
    {
        hash.add(part);
        size += std::int64_t(part.size());
        out.write(part.data(), std::streamsize(part.size()));
        return bool(out) && !job.stopped();
    };

    const std::string why = PackedFile::readFile(packed, copy);

    out << SetupPayload::tail(std::int64_t(text.size()), size, hash.finish());
    out.close();

    if (why.empty() && out)
    {
        return {};
    }

    std::error_code ec;

    std::filesystem::remove(Fs::path(file), ec);
    return job.stopped() ? "cancelled" : "cannot write " + file;
}

} // namespace updraft::installers
