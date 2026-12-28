#include "../../apps/updraft9x/src/BatchWrapper.h"
#include "support/Test.h"

using updraft::win9x::BatchWrapper;

class TstBatchWrapper
{
public:
    void callsTheScriptAndSavesItsCode()
    {
        const std::string text = BatchWrapper::text("C:\\U\\FIX.BAT", { "/S", "A:B" }, "C:\\U\\CODE.TXT");

        CHECK(text.find("\r\ncall C:\\U\\FIX.BAT /S A:B\r\n") != std::string::npos);
        CHECK(text.find("> C:\\U\\CODE.TXT\r\n") != std::string::npos);

        std::size_t from = 0;

        for (std::size_t end; (end = text.find("\r\n", from)) != std::string::npos; from = end + 2)
        {
            CHECK(end - from <= 127); // COMMAND.COM cuts the rest off
        }

        CHECK_EQ(from, text.size());

        // each code is asked for once, the highest last
        for (const int code : { 0, 1, 9, 10, 254, 255 })
        {
            CHECK(text.find((code ? " " : "(") + std::to_string(code) + (code == 255 ? ")" : " ")) !=
                  std::string::npos);
        }

        CHECK(BatchWrapper::text(std::string(130, 'A'), {}, "R").empty());
    }

    void startsAnotherShellForTheOutput()
    {
        CHECK_EQ(BatchWrapper::printingTo("C:\\WINDOWS\\COMMAND.COM", "C:\\U\\RUN.BAT", "C:\\U\\OUT.TXT"),
                 std::string("@echo off\r\nC:\\WINDOWS\\COMMAND.COM /E:4096 /C C:\\U\\RUN.BAT > C:\\U\\OUT.TXT\r\n"));
        CHECK(BatchWrapper::printingTo("C:\\WINDOWS\\COMMAND.COM", "C:\\U\\RUN.BAT", std::string(100, 'A')).empty());
    }

    void refusesWhatTheShellsWouldChange()
    {
        CHECK_EQ(BatchWrapper::refusal({ "/S", "C:\\DIR", "a-b_c.d" }), std::string());

        for (const char* bad :
             { "", "two words", "%PATH%", "a>b", "a|b", "a&b", "a^b", "(a)", "a!", "a,b", "a;b", "a=b", "\"a\"" })
        {
            CHECK(!BatchWrapper::refusal({ bad }).empty());
        }
    }

    void readsOnlyAPlainCode()
    {
        CHECK_EQ(BatchWrapper::exitCode("5 \r\n").value_or(-1), 5);
        CHECK_EQ(BatchWrapper::exitCode("0").value_or(-1), 0);

        for (const char* bad : { "", " 5", "ECHO is off", "256", "-1", "5x" })
        {
            CHECK(!BatchWrapper::exitCode(bad));
        }
    }
};

UPDRAFT_CASE(TstBatchWrapper, callsTheScriptAndSavesItsCode)
UPDRAFT_CASE(TstBatchWrapper, startsAnotherShellForTheOutput)
UPDRAFT_CASE(TstBatchWrapper, refusesWhatTheShellsWouldChange)
UPDRAFT_CASE(TstBatchWrapper, readsOnlyAPlainCode)
