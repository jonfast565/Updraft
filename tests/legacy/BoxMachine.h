// +--------------------------------------------------------------------------------------------------+
// | File:        BoxMachine.h                                                                        |
// | Description: A machine with one file, in memory: an installer with its packages.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeMachine.h"
#include "MemoryStream.h"

namespace updraft::test
{

// A machine with one file, in memory: an installer with its packages. What is copied out of it is kept, too.
class BoxMachine : public FakeMachine
{
public:
    explicit BoxMachine(std::string bytes)
        : m_bytes(std::move(bytes))
    {}

    std::unique_ptr<legacy::Stream> open(const std::string&, bool write) override
    {
        return write ? std::unique_ptr<legacy::Stream>(std::make_unique<Copy>(copied))
                     : std::make_unique<MemoryStream>(m_bytes);
    }

    bool remove(const std::string&) override
    {
        copied.clear();
        return true;
    }

    std::string copied;

private:
    class Copy : public legacy::Stream
    {
    public:
        explicit Copy(std::string& to)
            : m_to(to)
        {
            m_to.clear();
        }

        std::ptrdiff_t read(char*, std::size_t) override { return -1; }

        bool write(const char* data, std::size_t size) override
        {
            m_to.append(data, size);
            return true;
        }

        bool finish() override { return true; }

    private:
        std::string& m_to;
    };

    std::string m_bytes;
};

} // namespace updraft::test
