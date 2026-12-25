#pragma once
#include "updraft/legacy/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy {

// A program that runs here for the person at the screen, or a service that people here may restart.
struct UPDRAFT_LEGACY_EXPORT Program {
    std::string id;                  // what the system knows it by; checked again before it is ended, as numbers are used again
    std::string name, window;        // the title of its window, or how a service is
    std::int64_t bytes = -1;         // of memory; -1 = not known
    bool service = false;
    bool asks = true;                // it can be asked to close
    bool force = false;              // the system can end it without asking, and lives on
    std::string fixed;               // why it can't be ended from here; "" = it can
    bool operator==(const Program &) const = default;
};

// What a window needs from its system to show programs and end them, with the rights of whoever sits there: never through the client, which may have more.
class UPDRAFT_LEGACY_EXPORT Programs {
public:
    virtual ~Programs() = default;
    // One's own, without the system's and Updraft's; of the services only those named. nullopt: it can't be read now.
    virtual std::optional<std::vector<Program>> list(const std::vector<std::string> &services) = 0;
    // "" = it was asked to close, or is ended or restarted; else why not.
    virtual std::string end(const Program &program, bool force) = 0;

    static bool ofWindows(std::string_view file);    // by its file's name: Windows' own, without which it stops or loses its desktop, or Updraft's
};

// The list as the windows show it: what is looked for, which one is chosen, and what became of ending it.
class UPDRAFT_LEGACY_EXPORT Running {
public:
    void fill(std::optional<std::vector<Program>> all);      // keeps what is looked for and chosen
    bool known() const { return m_known; }                   // it was read at least once
    void seek(const std::string &text);
    const std::string &sought() const { return m_sought; }
    std::vector<const Program *> shown() const;
    int row() const;                                         // of the chosen one, -1 without
    void choose(int row);
    const Program *chosen() const;
    bool canEnd() const;
    bool forces() const;                                     // it was asked and is still there, or can't be asked
    bool asked() const { return !m_chosen.empty() && m_chosen == m_asked; }
    const std::string &trouble() const { return m_trouble; }
    bool end(Programs &programs);                            // the chosen one
    std::string nothing() const;                             // what to say when there is no row
    static std::string size(std::int64_t bytes);             // "1.4 MB", "-" when it is not known

private:
    std::vector<Program> m_all;
    bool m_known = false, m_failed = false;
    std::string m_sought, m_chosen, m_asked, m_trouble;      // m_chosen and m_asked: an id
};

} // namespace updraft::legacy
