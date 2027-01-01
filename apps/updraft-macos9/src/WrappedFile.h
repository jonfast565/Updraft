// +--------------------------------------------------------------------------------------------------+
// | File:        WrappedFile.h                                                                       |
// | Description: A file with both its forks as the one plain file a MacBinary is, made while it is   |
// |              read.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacFile.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <memory>
#include <string>

namespace updraft::macos9
{

// A file with both its forks as the one plain file a MacBinary is, made while it is read.
class WrappedFile : public legacy::Stream
{
public:
    static std::unique_ptr<legacy::Stream> open(const FSSpec& file, const CInfoPBRec& about, std::uint64_t from);
    static std::uint64_t size(const CInfoPBRec& about);

    std::ptrdiff_t read(char* to, std::size_t max) override;

    bool write(const char*, std::size_t) override { return false; }

    bool finish() override { return true; }

private:
    // The header, a fork, or what fills its last 128 bytes.
    struct Part
    {
        std::uint64_t size = 0;
        std::uint64_t at = 0;
        std::unique_ptr<legacy::Stream> file; // null: `text`, and zeros after it
        std::string text;
    };

    static constexpr int kParts = 5;

    bool skip(std::uint64_t count);

    Part m_parts[kParts];
    int m_part = 0;
};

} // namespace updraft::macos9
