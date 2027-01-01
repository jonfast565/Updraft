#include "RiscHost.h"

#include "Tcp.h"
#include "updraft/base/PathBuilder.h"
#include "updraft/legacy/BsdDatagrams.h"
#include "updraft/legacy/RiscOsFileType.h"

#include <kernel.h>
#include <swis.h>
#include <unistd.h>
#include <cstdlib>
#include <ctime>

namespace updraft::riscos
{

using legacy::RiscOsFileType;
using legacy::RunResult;

const std::string& RiscHost::programFolder()
{
    static const std::string found = RiscFile::real("<Updraft$Dir>"); // !Run says where it is

    return found;
}

std::string RiscHost::machineName() const
{
    return RiscSystem::variable("Inet$HostName");
}

std::vector<RiscHost::Volume> RiscHost::volumes() const
{
    constexpr double kGib = 1024.0 * 1024 * 1024;
    std::vector<Volume> out;

    const std::string own = programFolder().substr(0, programFolder().find('$') + 1);
    for (const std::string& path : { RiscComputer::home(), own })
    {
        const RiscFile::Room room = RiscFile::room(path);
        const std::string shown = path.substr(0, path.rfind(".$"));
        if (room.all > 0 && (out.empty() || out.front().shown != shown))
        {
            out.push_back({ shown, out.empty(), double(room.all) / kGib, double(room.all - room.free) / kGib });
        }
    }

    return out;
}

// A new file gets the type its name stands for, which it keeps when it is filled.
std::unique_ptr<legacy::Stream> RiscHost::open(const std::string& path, bool write)
{
    if (write && RiscFile::kind(path) == RiscFile::Kind::None &&
        !RiscFile::make(path, RiscOsFileType::of(base::PathBuilder::of(base::PathStyle::RiscOs).nameOf(path))))
    {
        return nullptr;
    }

    return Host::open(path, write);
}

bool RiscHost::commit(std::FILE* file)
{
    return std::fflush(file) == 0 && fsync(fileno(file)) == 0;
}

std::vector<RiscHost::Listed> RiscHost::list(const std::string& folder)
{
    std::vector<Listed> out;

    for (const RiscFile::Entry& e : RiscFile::list(folder).value_or(std::vector<RiscFile::Entry>()))
    {
        if (!e.folder)
        {
            out.push_back({ base::PathBuilder::of(base::PathStyle::RiscOs).nameOf(e.name), e.size, e.changed });
        }
    }

    return out;
}

std::string RiscHost::realPath(const std::string& folder) const
{
    const std::string real = RiscFile::real(folder);

    return real.empty() ? folder : real;
}

std::unique_ptr<legacy::Datagrams> RiscHost::datagrams()
{
    const auto pause = [this]
    {
        return (!onPause || onPause()) && goesOn();
    };

    return std::make_unique<legacy::BsdDatagrams>(pause);
}

std::unique_ptr<legacy::Stream> RiscHost::connect(const std::string& server, int port, std::string* why)
{
    const auto pause = [this]
    {
        return (!onPause || onPause()) && goesOn();
    };

    return Tcp::connect(server, port, kPatience, pause, why);
}

// RISC OS has a random source of its own from 5.24 on. Without it the pool measures how long small things take.
void RiscHost::gather(legacy::RandomPool& random)
{
    unsigned char bytes[64];
    if (!_swix(CryptRandom_Block, _INR(0, 1), bytes, sizeof bytes))
    {
        random.trust(bytes, sizeof bytes);
    }

    random.number(RiscSystem::ticks());
    random.number(RiscSystem::nanoseconds());
    random.number(std::time(nullptr));
    random.number(RiscFile::room(programFolder()).free);
}

std::unique_ptr<legacy::Stream> RiscHost::secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                                  std::string* why)
{
    m_tls.gather = &RiscHost::gather;
    m_tls.clock = &RiscSystem::nanoseconds;
    return m_tls.over(std::move(plain), server, why);
}

void RiscHost::happened(const void* event, std::size_t size)
{
    m_tls.random().add(event, size);
    m_tls.random().number(RiscSystem::nanoseconds());
}

std::string RiscHost::refusal(const InstallerSpec&, const std::string&) const
{
    return "RISC OS has no installers that say how they ended: publish an Updraft package";
}

RunResult RiscHost::run(const legacy::RunRequest&)
{
    return { RunResult::End::NotStarted, -1, refusal({}, {}) };
}

bool RiscHost::tellsHowItEnded(const std::string& file) const
{
    const std::string end = std::string(".") + kProgram;

    return file.size() > end.size() && file.ends_with(end) && RiscFile::real(file) == program();
}

// Starting a task comes back when it ends, or when it waits for the desktop the first time, which this client does not
// when it is asked something.
RunResult RiscHost::runInstalled(const legacy::RunRequest& request)
{
    using End = RunResult::End;
    constexpr const char* kCode = "Sys$ReturnCode";
    constexpr const char* kNotSaid = "99";

    if (RiscFile::kind(request.file) == RiscFile::Kind::None)
    {
        return { End::NotStarted, -1, request.file + " is not on this computer" };
    }

    std::string command = "Run " + request.file;

    for (const std::string& a : request.args)
    {
        if (a.empty() || a.find_first_of(" \"<|") != std::string::npos)
        {
            return { End::NotStarted, -1, "RISC OS can't pass this to a program: " + a };
        }

        command += " " + a;
    }

    if (tellsHowItEnded(request.file))
    {
        command = "Obey " + programFolder() + ".Ask" + command.substr(command.find(' ', 4)); // with the memory it needs
    }

    setenv(kCode, kNotSaid, 1);

    const _kernel_oserror* error = _swix(Wimp_StartTask, _IN(0), command.c_str());
    if (error)
    {
        return { End::NotStarted, -1, error->errmess };
    }

    if (!tellsHowItEnded(request.file))
    {
        return { End::Unknown, -1, "RISC OS can't tell how an application ended" };
    }

    return { End::Exited, std::atoi(RiscSystem::variable(kCode).c_str()), {} };
}

void RiscHost::working(const std::string& what)
{
    if (onWorking)
    {
        onWorking(what);
    }
}

void RiscHost::step(const legacy::Step& step)
{
    if (onStep)
    {
        onStep(step);
    }
}

void RiscHost::progress(int percent)
{
    if (onProgress)
    {
        onProgress(percent);
    }
}

} // namespace updraft::riscos
