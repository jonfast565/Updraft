// +--------------------------------------------------------------------------------------------------+
// | File:        RiscSystem.h                                                                        |
// | Description: Facts about this computer and its RISC OS.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

namespace updraft::riscos
{

// Facts about this computer and its RISC OS.
class RiscSystem
{
public:
    static std::string variable(const std::string& name); // "" when it isn't set
    static std::string version();                         // "5.30"
    static std::string name();                            // "RISC OS 5.30"
    static std::uint32_t ticks();                         // hundredths of a second since it started
    static std::uint64_t nanoseconds();                   // the finest clock there is
    static std::string obey(const std::string& command);  // "" or the error

private:
    static std::string info(int item);
};

} // namespace updraft::riscos
