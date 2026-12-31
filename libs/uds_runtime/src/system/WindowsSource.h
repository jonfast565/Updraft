// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsSource.h                                                                     |
// | Description: Windows: a plain stream.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileSource.h"

#include <fstream>
#include <string>

namespace updraft::uds
{

// Windows: a plain stream.
class WindowsSource : public FileSource
{
public:
    explicit WindowsSource(const std::string& path);
    std::ptrdiff_t read(char* to, std::size_t size) override;

protected:
    std::string doubted(const std::string& path) const override;

private:
    std::ifstream m_in;
};

} // namespace updraft::uds
