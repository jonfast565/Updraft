#include "updraft/installers/RpmWriter.h"

#include "PackedStream.h"
#include "RpmFiles.h"
#include "RpmHeader.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/LegacyDigest.h"
#include "updraft/base/ScratchDir.h"

#include <fstream>

namespace updraft::installers
{

using base::Crypto;
using base::LegacyDigest;

std::string RpmWriter::write(const LinuxContents& contents, const std::string& file, const Job& job)
{
    if (PackedFile::total(contents.files) > kMost)
    {
        return "An RPM package can't hold more than 2 GB";
    }

    const base::ScratchDir work;
    Payload payload;
    payload.file = work.path() + "/payload";
    PackedStream packed(payload.file,
                        contents.compressed ? PackedStream::Packing::Gzip : PackedStream::Packing::Stored);
    RpmFiles files;

    if (std::string why = pack(contents, &packed, &files, job); !why.empty())
    {
        return why;
    }

    payload.size = packed.size();
    payload.plainSize = packed.plainSize();

    std::string why;
    const std::string head = header(contents, files, Crypto::toHex(packed.sha256()));
    const std::string proof = signature(head, payload, &why);

    if (!why.empty())
    {
        return why;
    }

    std::ofstream out(base::Fs::path(file), std::ios::binary | std::ios::trunc);

    out << lead(contents) << proof << head;

    const auto copy = [&out](std::string_view piece)
    {
        out.write(piece.data(), std::streamsize(piece.size()));
        return bool(out);
    };

    why = PackedFile::readFile(payload.file, copy);
    out.close();
    return out ? why : "cannot write " + file;
}

std::string RpmWriter::pack(const LinuxContents& contents, PackedStream* out, RpmFiles* list, const Job& job)
{
    std::vector<PackedFile> files = contents.files;
    const std::int64_t total = PackedFile::total(files);
    std::int64_t done = 0;

    PackedFile::sort(&files);

    const auto went = [&](std::int64_t bytes)
    {
        done += bytes;

        if (job.progress)
        {
            job.progress(done, total);
        }

        return !job.stopped();
    };

    std::uint32_t ino = 1;
    for (const PackedFile& file : files)
    {
        const bool isLink = file.in(PackedFile::Kind::Link);
        const std::int64_t bytes = isLink ? std::int64_t(file.target.size()) : file.size;
        std::string digest;

        // every file in the header is in the archive, folders too
        out->put(RpmFiles::cpioHead(ino, RpmFiles::mode(file), "." + file.path, bytes));

        if (std::string why = addBytes(file, out, &digest, went); !why.empty())
        {
            return job.stopped() ? "cancelled" : why;
        }

        out->put(RpmFiles::padding(bytes));
        list->add(file, ino++, digest);
    }

    out->put(RpmFiles::cpioHead(0, 0, "TRAILER!!!", 0));
    return out->finish() ? std::string() : std::string("cannot write to the temporary folder");
}

std::string RpmWriter::addBytes(const PackedFile& file, PackedStream* out, std::string* digest,
                                const std::function<bool(std::int64_t)>& went)
{
    if (file.in(PackedFile::Kind::Folder))
    {
        return {};
    }

    if (file.in(PackedFile::Kind::Link))
    {
        return out->put(file.target) ? std::string() : std::string("cannot write to the temporary folder");
    }

    base::Sha256 hash;

    const auto take = [&](std::string_view piece)
    {
        hash.add(piece);
        return out->put(piece) && went(std::int64_t(piece.size()));
    };

    std::string why = file.read(take);
    *digest = Crypto::toHex(hash.finish());

    return why;
}

std::string RpmWriter::header(const LinuxContents& contents, const RpmFiles& files, const std::string& payloadDigest)
{
    RpmHeader made;

    addAbout(&made, contents, std::uint32_t(files.total));
    addScripts(&made, contents);
    addFiles(&made, files);
    addPayload(&made, payloadDigest);
    addRelations(&made, contents);
    return made.build(63);
}

void RpmWriter::addAbout(RpmHeader* header, const LinuxContents& contents, std::uint32_t size)
{
    header->string(1000, contents.name);
    header->string(1001, contents.version);
    header->string(1002, "1");
    header->string(1004, contents.summary, true);
    header->string(1005, contents.summary, true);
    header->int32(1006, { 0u });
    header->string(1007, "localhost");
    header->int32(1009, { size });
    header->string(1014, "Proprietary");
    header->string(1016, "Applications/System", true);
    header->string(1021, "linux");
    header->string(1022, contents.arch);

    if (!contents.maintainer.empty())
    {
        header->string(1011, contents.maintainer);
    }
}

void RpmWriter::addScripts(RpmHeader* header, const LinuxContents& contents)
{
    if (!contents.afterInstall.empty())
    {
        header->string(1024, "#!/bin/sh\nset -e\n" + contents.afterInstall);
        header->string(1086, "/bin/sh");
    }

    // $1 is the number of installed versions after this transaction: 0 only when the last one is being removed
    if (!contents.beforeRemove.empty())
    {
        header->string(1025, "#!/bin/sh\nif [ \"$1\" -eq 0 ]; then\n" + contents.beforeRemove + "fi\nexit 0\n");
        header->string(1087, "/bin/sh");
    }
}

void RpmWriter::addFiles(RpmHeader* header, const RpmFiles& files)
{
    header->int32(1028, files.sizes);
    header->int16(1030, files.modes);
    header->int16(1033, files.rdevs);
    header->int32(1034, files.mtimes);
    header->strings(1035, files.digests);
    header->strings(1036, files.linktos);
    header->int32(1037, files.flags);
    header->strings(1039, files.users);
    header->strings(1040, files.groups);
    header->int32(1045, files.verify);
    header->int32(1095, files.devices);
    header->int32(1096, files.inodes);
    header->strings(1097, files.langs);
    header->int32(1116, files.dirIdx);
    header->strings(1117, files.basenames);
    header->strings(1118, files.dirnames);
}

void RpmWriter::addPayload(RpmHeader* header, const std::string& digest)
{
    header->string(1124, "cpio");
    header->string(1125, "gzip");
    header->string(1126, "9");
    header->int32(5011, { 8u }); // file digests are SHA-256

    // modern rpm refuses a package with no payload digest ("no digest"): SHA-256 of the payload as stored
    header->strings(5092, { digest });
    header->int32(5093, { 8u });
}

void RpmWriter::addRelations(RpmHeader* header, const LinuxContents& contents)
{
    constexpr std::uint32_t kEqual = 8;
    constexpr std::uint32_t kOfRpm = 0x1000000u | 0xAu; // a feature of rpm, of this version at least

    std::vector<std::string> names =
    {
        "rpmlib(CompressedFileNames)", "rpmlib(PayloadFilesHavePrefix)", "rpmlib(FileDigests)"
    };

    std::vector<std::uint32_t> flags = { kOfRpm, kOfRpm, kOfRpm };
    std::vector<std::string> versions = { "3.0.4-1", "4.0-1", "4.6.0-1" };

    if (!contents.afterInstall.empty() || !contents.beforeRemove.empty())
    {
        names.insert(names.begin(), "/bin/sh");
        flags.insert(flags.begin(), 0);
        versions.insert(versions.begin(), "");
    }

    header->strings(1047, { contents.name });
    header->int32(1112, { kEqual });
    header->strings(1113, { contents.version + "-1" });
    header->strings(1049, names);
    header->int32(1048, flags);
    header->strings(1050, versions);
}

std::string RpmWriter::signature(const std::string& header, const Payload& payload, std::string* why)
{
    LegacyDigest::Md5 all;

    const auto take = [&all](std::string_view piece)
    {
        all.add(piece);
        return true;
    };

    all.add(header);

    *why = PackedFile::readFile(payload.file, take);

    RpmHeader made;

    made.string(269, Crypto::toHex(LegacyDigest::sha1(header)));
    made.string(273, Crypto::sha256Hex(header));
    made.int32(1000, { std::uint32_t(std::int64_t(header.size()) + payload.size) });
    made.bin(1004, all.finish());
    made.int32(1007, { std::uint32_t(payload.plainSize) }); // the uncompressed size

    std::string blob = made.build(62);

    while (blob.size() % 8)
    {
        blob += '\0';
    }

    return blob;
}

std::string RpmWriter::lead(const LinuxContents& contents)
{
    std::string name = (contents.name + '-' + contents.version + "-1").substr(0, 65);

    name.resize(66, '\0');

    std::string lead;

    RpmHeader::be32(lead, 0xedabeedb);
    lead += char(3);
    lead += char(0);
    RpmHeader::be16(lead, 0); // binary package
    RpmHeader::be16(lead, contents.arch == "aarch64" ? 19 : 1);
    lead += name;
    RpmHeader::be16(lead, 1); // linux
    RpmHeader::be16(lead, 5); // header-style signature
    lead += std::string(16, '\0');
    return lead;
}

} // namespace updraft::installers
