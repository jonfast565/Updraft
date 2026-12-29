#include "../../apps/updraft9x/src/PifFile.h"
#include "support/Test.h"

using updraft::win9x::PifFile;

class TstPifFile
{
public:
    static int at(const std::string& file, std::size_t place)
    {
        return int(static_cast<unsigned char>(file[place]) | static_cast<unsigned char>(file[place + 1]) << 8);
    }

    // The places are those of 3.1's own DOSPRMPT.PIF.
    void hasTheLayoutOfWindows31()
    {
        const std::string file = PifFile::text("C:\\COMMAND.COM", "/C RUN.BAT", "C:\\UPDRAFT");

        REQUIRE(file.size() == 545);
        CHECK(std::string(file.c_str() + 0x24) == "C:\\COMMAND.COM");
        CHECK(std::string(file.c_str() + 0x65) == "C:\\UPDRAFT");
        CHECK(std::string(file.c_str() + 0xa5) == "/C RUN.BAT");
        CHECK(std::string(file.c_str() + 0x1e1) == "/C RUN.BAT");
        CHECK(file.substr(0xe5, 10) == std::string("\x7f\x01\x00\xff\x19\x50\x00\x00\x07\x00", 10));
        CHECK(std::string(file.c_str() + 0x171) == "MICROSOFT PIFEX");
        CHECK(at(file, 0x181) == 0x187);
        CHECK(at(file, 0x197) == 0x1a3);
        CHECK(std::string(file.c_str() + 0x1a3) == "WINDOWS 386 3.0");
        CHECK(at(file, 0x1b3) == 0xffff);
        CHECK(at(file, 0x1b5) == 0x1b9);
        CHECK((at(file, 0x1c9) & 0x000a) == 0x0002); // goes on in the background, and in a window
    }

    void refusesWhatIsTooLong()
    {
        CHECK(PifFile::text("C:\\COMMAND.COM", std::string(64, 'a'), "C:\\").empty());
        CHECK(!PifFile::text("C:\\COMMAND.COM", std::string(63, 'a'), "C:\\").empty());
    }
};

UPDRAFT_CASE(TstPifFile, hasTheLayoutOfWindows31)
UPDRAFT_CASE(TstPifFile, refusesWhatIsTooLong)
