#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/Host.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::lite {

// The last thing that happened to a product.
struct UPDRAFT_LITE_EXPORT Attempt {
    // Started is written before anything runs: found again later, it means the machine stopped halfway.
    // Opened: a person had to finish it, or this system cannot tell how it ended; never counted as installed.
    enum class Result { None, Started, Opened, Installed, Failed };
    Result result = Result::None;
    base::Version version;
    base::TimePoint at{};
    std::string message;

    static std::string name(Result r);
    static std::optional<Result> fromName(std::string_view name);
};

// A person's "install it later": at a time of their choice, or (none) when the settings' schedule next allows it.
struct UPDRAFT_LITE_EXPORT Later {
    base::Version version;
    std::optional<base::TimePoint> at;
};

struct UPDRAFT_LITE_EXPORT ProductState {
    std::optional<base::Version> installed;
    std::optional<base::Version> previous;         // what `installed` replaced
    std::optional<base::Version> skipped;          // not offered; a newer one is
    std::optional<Later> later;
    std::optional<base::Version> offered;          // what is on offer...
    std::optional<base::TimePoint> since;          // ...and since when: a publisher may force it after a while
    std::string channel;                           // chosen here, "" = the settings'
    Attempt last;
    std::optional<base::TimePoint> restartAsked;   // a restart after this moment settles it
};

// What must survive: which policy was accepted (an older one is never accepted again), and what was installed.
struct UPDRAFT_LITE_EXPORT State {
    static constexpr std::size_t kMaxBytes = 3 * 1024 * 1024;

    std::int64_t policySerial = -1;     // -1: none accepted yet
    std::string policySha256;           // of the accepted document: a serial never stands for two of them
    std::map<std::string, ProductState> products;
    bool paused = false;                // nothing installs by itself
    std::string machine;                // an ID made here, for a computer without a name
    std::string keys;                   // TrustedKeys::toJson(), "" while the configured key is all there is
    struct Past { std::string product; Attempt attempt; };
    static constexpr std::size_t kMaxHistory = 50;
    std::vector<Past> history;          // what ended, oldest first; the oldest go when there are more
    void ended(const std::string &product, const Attempt &attempt);

    std::string toJson() const;
    static std::optional<State> fromJson(std::string_view json, std::string *error);
};

// One file and its backup. The old systems cannot replace a file in one step, so the new state is written beside the old
// one, the old one is kept as the backup, and then the new one takes its name. A machine that stops at any point is left
// with at least one whole file.
class UPDRAFT_LITE_EXPORT StateFile {
public:
    StateFile(Host &host, std::string folder);
    // A machine without any state file starts empty. One whose files are all damaged gets nullopt: starting empty would
    // accept an old policy again.
    std::optional<State> load(std::string *why) const;
    bool save(const State &state, std::string *why) const;

private:
    std::string path(std::string_view name) const;
    Host &m_host;
    std::string m_folder;
};

} // namespace updraft::lite
