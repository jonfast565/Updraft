#include "PifFile.h"

#include "Bytes.h"

namespace updraft::win9x
{

namespace
{

constexpr std::size_t kLongest = 63;
constexpr unsigned kEnd = 0xffff;
constexpr unsigned kInBackground = 0x0002;
constexpr unsigned kFindsIdle = 0x1000; // gives its time away while it waits

}

std::string PifFile::text(const std::string& program, const std::string& arguments, const std::string& folder)
{
    if (program.size() > kLongest || arguments.size() > kLongest || folder.size() > kLongest)
    {
        return {};
    }

    Bytes out(0x221);

    out.put(0x02, std::string(30, ' '));
    out.put(0x02, "Updraft");
    out.numbers(0x20, { 640, 128 }); // memory in KB: wanted, needed
    out.put(0x24, program);
    out.put(0x63, "\x10"); // the window closes at the end
    out.put(0x65, folder);
    out.put(0xa5, arguments);
    out.numbers(0xe5, { 0x017f, 0xff00, 0x5019, 0, 0x0007 }); // 25 lines of 80 columns
    out.part(0x171, "MICROSOFT PIFEX", 0x187, 0, 0x171);
    out.part(0x187, "WINDOWS 286 3.0", 0x1a3, 0x19d, 6);
    out.part(0x1a3, "WINDOWS 386 3.0", kEnd, 0x1b9, 0x68);
    out.numbers(0x1b9, { 640, 128, 100, 50, 1024, 0, 1024, 0, kInBackground | kFindsIdle, 0x0002, 0x001f });
    out.put(0x1e1, arguments); // in 386 enhanced mode these count
    return out.take();
}

} // namespace updraft::win9x
