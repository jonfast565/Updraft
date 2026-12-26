#pragma once
#include "updraft/manage/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::manage {

enum class ServiceState : std::uint8_t { Unknown, Running, Stopped, Failed, Busy, Finished };   // Busy: on its way; Finished: it did what it is for and ended
enum class AtStart : std::uint8_t { Unknown, On, Off, Fixed };   // whether it starts with the system; Fixed: that can't be switched
enum class ServiceOp : std::uint8_t { Start, Stop, Restart, Enable, Disable };
enum class LogLevel : std::uint8_t { Error, Warning, Info, Debug };

struct Service {
    std::string name, title;
    ServiceState state = ServiceState::Unknown;
    AtStart atStart = AtStart::Unknown;
    std::uint64_t pid = 0;
    std::string fixed;                 // why it is not to be controlled: own-service, system-service; "" = it is
    bool forbidden = false;            // nobody can start it until that is changed ("disabled" on Windows); only told on the machine itself
};

struct Process {
    std::uint64_t pid = 0, parent = 0;
    std::uint64_t started = 0;         // when, in the system's own unit: with the number, it is one process and no other
    std::uint64_t cpuMs = 0;           // processor time used so far
    std::uint64_t memory = 0;          // bytes
    std::string user, name, command;   // command: with its arguments, which may hold secrets: only ever inside the session
    std::string fixed;                 // why it is not to be ended: own-process, system-process; "" = it is
};

struct LogLine {
    std::int64_t ms = 0;               // since 1970
    LogLevel level = LogLevel::Info;
    std::string source, text;
};

struct UPDRAFT_MANAGE_EXPORT LogFilter {
    static constexpr std::uint32_t kMaxMinutes = 30 * 24 * 60;
    static constexpr std::uint32_t kMost = 2000;
    std::uint32_t minutes = 60;        // how far back
    LogLevel level = LogLevel::Error;  // this and worse
    std::string source, text;          // "" = any; the text wherever it is in the line, however its letters are written
    std::uint32_t most = 200;          // only the newest that match
    bool follow = false;               // and then what comes, as it comes

    bool valid() const;
    // `also`: another name of the source, such as its service.
    bool matches(const LogLine &l, std::string_view also = {}) const;
};

// The most of everything one side sends, so that nothing a system says ends the session.
class UPDRAFT_MANAGE_EXPORT Limits {
public:
    static constexpr std::size_t kName = 256;
    static constexpr std::size_t kTitle = 400;
    static constexpr std::size_t kCommand = 1000;
    static constexpr std::size_t kText = 4000;
    static constexpr std::size_t kCode = 40;
    static constexpr std::size_t kServices = 4000;
    static constexpr std::size_t kProcesses = 10000;
    static constexpr std::size_t kSources = 4000;
    static std::string cut(std::string_view s, std::size_t most);   // valid UTF-8, one line
    static bool serviceName(const std::string &name);               // one a setting may hold: a line, and no option of a tool
    static Service tidy(Service s);
    static Process tidy(Process p);
    static LogLine tidy(LogLine l);
};

class UPDRAFT_MANAGE_EXPORT Words {
public:
    static const char *of(ServiceOp op);            // Start, Stop, ...: for the record
};

} // namespace updraft::manage
