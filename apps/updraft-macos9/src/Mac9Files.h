// +--------------------------------------------------------------------------------------------------+
// | File:        Mac9Files.h                                                                         |
// | Description: What the client and its installer both need of System 6 to Mac OS 9: files, the     |
// |              clock and the letters.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Host.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::macos9
{

// What the client and its installer both need of System 6 to Mac OS 9: files, the clock and the letters.
class Mac9Files : public legacy::Host
{
public:
    legacy::Paths paths() const override { return legacy::Paths(legacy::Paths::Style::Classic); }

    legacy::Charset::Name charset() const override { return legacy::Charset::Name::MacRoman; }

    base::TimePoint now() const override;
    std::int64_t uptimeMilliseconds() const override;
    bool makeFolder(const std::string& path) override;
    std::unique_ptr<legacy::Stream> open(const std::string& path, bool write) override;
    std::vector<Listed> list(const std::string& folder) override;
    std::string realPath(const std::string& folder) const override;
    bool remove(const std::string& path) override;
    bool rename(const std::string& from, const std::string& to) override;

    static const std::string& programPath(); // where the application was when it was first asked
    static std::string programFolder();      // where the application is
    static long secondsFromGmt();            // this Mac's clock minus GMT
    static void useLocalTime();              // makes localtime() this Mac's; call it once, first

private:
    static std::string findProgram();
};

} // namespace updraft::macos9
