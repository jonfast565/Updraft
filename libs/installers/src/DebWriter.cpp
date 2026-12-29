#include "updraft/installers/DebWriter.h"

#include "TarPacker.h"

#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"

#include <filesystem>
#include <fstream>
#include <set>

namespace updraft::installers
{

using base::Fs;

std::string DebWriter::write(const LinuxContents& contents, const std::string& file, const Job& job)
{
    const base::ScratchDir work;
    const std::string data = work.path() + "/data";
    const std::string control = work.path() + "/control";
    std::string sums;

    if (std::string why = pack(withParents(contents.files), data, contents.compressed, &sums, job); !why.empty())
    {
        return why;
    }

    if (std::string why = pack(controlFiles(contents, sums), control, contents.compressed, nullptr, {}); !why.empty())
    {
        return why;
    }

    const std::string ending = contents.compressed ? ".gz" : "";
    const std::string format = "2.0\n";
    std::ofstream out(Fs::path(file), std::ios::binary | std::ios::trunc);

    out << "!<arch>\n" << memberHead("debian-binary", std::int64_t(format.size())) << format;

    // dpkg wants them in this order
    std::string why = addMember("control.tar" + ending, control, &out);

    if (why.empty())
    {
        why = addMember("data.tar" + ending, data, &out);
    }

    out.close();
    return why.empty() && !out ? "cannot write " + file : why;
}

std::vector<PackedFile> DebWriter::withParents(std::vector<PackedFile> files)
{
    std::set<std::string> known;

    for (const PackedFile& file : files)
    {
        known.insert(file.path);
    }

    std::vector<PackedFile> parents;

    for (const PackedFile& file : files)
    {
        for (std::size_t slash = file.path.find('/', 1); slash != std::string::npos;
             slash = file.path.find('/', slash + 1))
        {
            const std::string parent = file.path.substr(0, slash);
            if (known.insert(parent).second)
            {
                parents.push_back(PackedFile::folder(parent));
            }
        }
    }

    files.insert(files.end(), parents.begin(), parents.end());
    PackedFile::sort(&files);
    return files;
}

std::string DebWriter::pack(const std::vector<PackedFile>& files, const std::string& out, bool compressed,
                            std::string* sums, const Job& job)
{
    TarPacker tar(out, compressed, PackedFile::total(files), job);
    std::string why = tar.add(PackedFile::folder(""));

    for (const PackedFile& file : files)
    {
        if (why.empty())
        {
            why = tar.add(file);
        }
    }

    if (sums)
    {
        *sums = tar.sums();
    }

    return why.empty() ? tar.finish() : why;
}

std::vector<PackedFile> DebWriter::controlFiles(const LinuxContents& contents, const std::string& sums)
{
    const std::string control =
        "Package: " + contents.name + "\nVersion: " + contents.version + "\nArchitecture: " + contents.arch +
        "\nMaintainer: " + contents.maintainer +
        "\nInstalled-Size: " + std::to_string((PackedFile::total(contents.files) + 1023) / 1024) +
        "\nSection: misc\nPriority: optional\nDescription: " + contents.summary + "\n";
    const std::string shebang = "#!/bin/sh\nset -e\n";
    std::vector<PackedFile> files = { PackedFile::text("/control", control), PackedFile::text("/md5sums", sums) };

    if (!contents.afterInstall.empty())
    {
        files.push_back(PackedFile::text(
            "/postinst", shebang + "case \"$1\" in\nconfigure)\n" + contents.afterInstall + ";;\nesac\nexit 0\n",
            0755));
    }

    // dpkg runs prerm with "remove" for a real removal and "upgrade" while replacing the package
    if (!contents.beforeRemove.empty())
    {
        files.push_back(PackedFile::text(
            "/prerm", shebang + "case \"$1\" in\nremove)\n" + contents.beforeRemove + ";;\nesac\nexit 0\n", 0755));
    }

    return files;
}

std::string DebWriter::field(const std::string& value, std::size_t width)
{
    std::string text = value.substr(0, width);

    text.resize(width, ' ');
    return text;
}

std::string DebWriter::memberHead(const std::string& name, std::int64_t size)
{
    // names carry no trailing '/', as dpkg-deb writes them
    return field(name, 16) + field("0", 12) + field("0", 6) + field("0", 6) + field("100644", 8) +
           field(std::to_string(size), 10) + "`\n";
}

std::string DebWriter::addMember(const std::string& name, const std::string& from, std::ofstream* out)
{
    std::error_code ec;
    const auto size = std::int64_t(std::filesystem::file_size(Fs::path(from), ec));

    if (ec)
    {
        return "cannot read " + from;
    }

    *out << memberHead(name, size);

    const auto copy = [out](std::string_view piece)
    {
        out->write(piece.data(), std::streamsize(piece.size()));
        return bool(*out);
    };

    const std::string why = PackedFile::readFile(from, copy);

    if (size % 2 != 0)
    {
        *out << '\n';
    }

    return why;
}

} // namespace updraft::installers
