#include "updraft/base/MappedFile.h"

#include <filesystem>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::base
{

MappedFile::~MappedFile()
{
    close();
}

MappedFile::MappedFile(MappedFile&& o) noexcept
{
    *this = std::move(o);
}

MappedFile& MappedFile::operator=(MappedFile&& o) noexcept
{
    if (this == &o)
    {
        return *this;
    }

    close();
    m_data = std::exchange(o.m_data, nullptr);
    m_size = std::exchange(o.m_size, 0);
#ifdef _WIN32
    m_mapping = std::exchange(o.m_mapping, nullptr);
#endif
    return *this;
}

#ifdef _WIN32
// Written for Windows; not yet verified there.
bool MappedFile::open(const std::string& path, std::string* err)
{
    close();

    const std::wstring wide = std::filesystem::u8path(path).wstring();
    HANDLE file = CreateFileW(wide.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);

    if (file == INVALID_HANDLE_VALUE)
    {
        if (err)
        {
            *err = "cannot open " + path;
        }

        return false;
    }

    LARGE_INTEGER size{};
    const bool sized = GetFileSizeEx(file, &size);

    if (sized && size.QuadPart == 0)
    {
        CloseHandle(file);
        return true;
    }

    HANDLE mapping = sized ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;

    CloseHandle(file);

    void* view = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : nullptr;

    if (!view)
    {
        if (mapping)
        {
            CloseHandle(mapping);
        }

        if (err)
        {
            *err = "cannot map " + path;
        }

        return false;
    }

    m_mapping = mapping;
    m_data = view;
    m_size = std::size_t(size.QuadPart);
    return true;
}

void MappedFile::close()
{
    if (m_data)
    {
        UnmapViewOfFile(m_data);
    }

    if (m_mapping)
    {
        CloseHandle(m_mapping);
    }

    m_data = nullptr;
    m_mapping = nullptr;
    m_size = 0;
}
#else
bool MappedFile::open(const std::string& path, std::string* err)
{
    close();

    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);

    if (fd < 0)
    {
        if (err)
        {
            *err = "cannot open " + path;
        }

        return false;
    }

    struct stat st{};
    const bool sized =
        ::fstat(fd, &st) == 0; // the size of the file that is open, not of whatever the name points at now
    const auto size = sized ? std::size_t(st.st_size) : 0;
    void* p = (!sized || size == 0) ? nullptr : ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);

    ::close(fd);

    if (sized && size == 0)
    {
        return true;
    }

    if (!p || p == MAP_FAILED)
    {
        if (err)
        {
            *err = "cannot map " + path;
        }

        return false;
    }

    m_data = p;
    m_size = size;
    return true;
}

void MappedFile::close()
{
    if (m_data)
    {
        ::munmap(m_data, m_size);
    }

    m_data = nullptr;
    m_size = 0;
}
#endif

} // namespace updraft::base
