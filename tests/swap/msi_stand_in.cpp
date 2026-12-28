// Stands in for Windows Installer (msiexec.exe) in tst_swap and tst_portal. Its "packages" are text files of three
// lines: the file to write, what goes into it, and the exit code. It says how it was called in FILE.calls, and refuses
// to replace a later text by an earlier one unless GOBACK=1 is there, as installer/updraft.wxs does.
#include <cstdlib>
#include <fstream>
#include <string>

int main(int argc, char** argv)
{
    std::string package;
    std::string call;
    bool back = false;

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];

        call += (i > 1 ? " " : "") + arg.substr(arg.find_last_of("/\\") == 0 ? 0 : arg.find_last_of("/\\") + 1);
        back = back || arg == "GOBACK=1";
        package = i == 2 ? arg : package;
    }

    std::string target;
    std::string text;
    std::string code;
    std::ifstream in(package);

    std::getline(in, target);
    std::getline(in, text);
    std::getline(in, code);
    std::ofstream(target + ".calls", std::ios::app | std::ios::binary) << call << '\n';

    std::string there;

    std::ifstream(target) >> there;

    if (target.empty() || (there > text && !back))
    {
        return 1603;
    }

    if (code != "0" && code != "3010")
    {
        return std::atoi(code.c_str());
    }

    std::ofstream(target) << text;
    return std::atoi(code.c_str());
}
