// +--------------------------------------------------------------------------------------------------+
// | File:        MappedFile.h                                                                        |
// | Description: A whole file mapped read-only into memory (mmap / MapViewOfFile), unmapped on       |
// |              destruction.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::base
{

// A whole file mapped read-only into memory (mmap / MapViewOfFile), unmapped on destruction.
class UPDRAFT_BASE_EXPORT MappedFile
{
public:
    MappedFile() = default;
    ~MappedFile();
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    MappedFile(MappedFile&& other) noexcept;
    MappedFile& operator=(MappedFile&& other) noexcept;

    // False (with `err` set) when the file cannot be opened or mapped; an empty file maps to an empty view.
    bool open(const std::string& path, std::string* err = nullptr);

    std::string_view data() const { return { static_cast<const char*>(m_data), m_size }; }

    std::size_t size() const { return m_size; }

private:
    void close();
    void* m_data = nullptr;
    std::size_t m_size = 0;
#ifdef _WIN32
    void* m_mapping = nullptr;
#endif
};

} // namespace updraft::base
