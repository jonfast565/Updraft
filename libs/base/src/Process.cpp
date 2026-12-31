#include "updraft/base/Process.h"

#include "system/ProcessCalls.h"
#include "system/SystemCalls.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <cstdlib>
#include <filesystem>

namespace updraft::base
{

bool Process::isExecutableFile(const std::filesystem::path& p)
{
    std::error_code ec;

    return std::filesystem::is_regular_file(p, ec) && SystemCalls::here().processes().isExecutable(p);
}

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, std::string* err)
{
    return SystemCalls::here().processes().startDetached(program, args, workingDir, nullptr, {}, err);
}

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, const Environment& env, std::string* err)
{
    return SystemCalls::here().processes().startDetached(program, args, workingDir, &env, {}, err);
}

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, const Environment& env, const std::string& logFile,
                            std::string* err)
{
    return SystemCalls::here().processes().startDetached(program, args, workingDir, &env, logFile, err);
}

Process::Outcome Process::run(const std::string& program, const std::vector<std::string>& args, const Options& options)
{
    return SystemCalls::here().processes().run(program, args, options);
}

std::vector<std::string> Process::splitCommand(std::string_view command)
{
    return Text::splitCommand(command);
}

std::string Process::windowsProgram(const std::string& name, const std::string& systemFolder, const std::string& path,
                                    const std::function<bool(const std::string&)>& isFile)
{
    if (name.empty() || systemFolder.empty())
    {
        return {};
    }

    const std::string windows = Text::replaceAll(systemFolder, "\\", "/");
    const std::string root = windows.substr(0, windows.rfind('/'));
    std::vector<std::string> folders{ windows, root, windows + "/Wbem", windows + "/WindowsPowerShell/v1.0" };

    for (const std::string& dir : Text::split(Text::replaceAll(path, "\\", "/"), ';'))
    {
        if (dir.size() > 2 && ((dir[1] == ':' && dir[2] == '/') || dir.starts_with("//")))
        {
            folders.push_back(dir); // "." and "bin" would be the current folder's
        }
    }

    const bool complete = name.rfind('.') != std::string::npos;
    std::vector<std::string> endings{ ".exe", ".com", ".bat", ".cmd" };

    if (complete)
    {
        endings.insert(endings.begin(), "");
    }

    for (const std::string& dir : folders)
    {
        if (const std::string file = firstWithEnding(dir + (dir.ends_with('/') ? "" : "/") + name, endings, isFile);
            !file.empty())
        {
            return file;
        }
    }

    return {};
}

std::string Process::firstWithEnding(const std::string& path, const std::vector<std::string>& endings,
                                     const std::function<bool(const std::string&)>& isFile)
{
    for (const std::string& ending : endings)
    {
        if (const std::string file = path + ending; isFile(file))
        {
            return file;
        }
    }

    return {};
}

std::string Process::firstExecutable(const std::filesystem::path& given)
{
    for (const auto& candidate : SystemCalls::here().processes().candidates(given))
    {
        if (isExecutableFile(candidate))
        {
            return Fs::utf8(candidate);
        }
    }

    return {};
}

std::string Process::findExecutable(const std::string& name)
{
    if (name.empty())
    {
        return {};
    }

    const std::filesystem::path given = Fs::path(name);

    if (given.has_parent_path())
    {
        return firstExecutable(given);
    }

    const char* path = std::getenv("PATH");
    const char sep = SystemCalls::here().processes().listSeparator();
    for (const std::string& dir : Text::split(path ? path : "", sep))
    {
        if (!Fs::path(dir).is_absolute())
        {
            continue; // "" and "." would be the current folder, where anybody may have put it
        }

        if (const std::string found = firstExecutable(Fs::path(dir) / given); !found.empty())
        {
            return found;
        }
    }

    return {};
}

std::string Process::executableDir()
{
    const std::string exe = executablePath();

    return exe.empty() ? std::string() : Fs::utf8(Fs::path(exe).parent_path());
}

// The quoting CommandLineToArgvW undoes.
std::string Process::windowsCommandLine(const std::vector<std::string>& args)
{
    std::string line;

    for (std::size_t i = 0; i < args.size(); ++i)
    {
        if (i > 0)
        {
            line += ' ';
        }

        line += windowsArgument(args[i]);
    }

    return line;
}

std::string Process::windowsArgument(const std::string& argument)
{
    return Text::windowsArgument(argument);
}

std::vector<std::string> Process::arguments(int argc, char** argv)
{
    return SystemCalls::here().processes().arguments(argc, argv);
}

std::int64_t Process::currentPid()
{
    return SystemCalls::here().processes().ownPid();
}

bool Process::canPause()
{
    return SystemCalls::here().processes().canPause();
}

bool Process::isAlive(std::int64_t pid)
{
    return pid > 0 && SystemCalls::here().processes().isAlive(pid);
}

std::string Process::executablePath()
{
    const std::filesystem::path exe = SystemCalls::here().programFile();
    std::error_code ec;
    const std::filesystem::path real = std::filesystem::canonical(exe, ec);

    return exe.empty() || ec ? std::string() : Fs::utf8(real);
}

} // namespace updraft::base
