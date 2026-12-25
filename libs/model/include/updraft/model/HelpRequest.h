#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

// Somebody at a computer asks whoever looks after it for help: a subject from a short list, a note, and, only when they ticked it, the last
// problems of Updraft's own history. It goes to the fleet server like a report ({"type":"help_request", machine, "request":{...}}); an answer
// is a signed message. What became of it comes back with the answer to a report (HelpState). Server, agents and old clients share it.
struct UPDRAFT_MODEL_EXPORT HelpRequest {
    static constexpr std::size_t kNote = 1000;                     // characters
    static constexpr std::size_t kProblems = 20;
    static constexpr std::size_t kProblemText = 200;
    static constexpr int kPerDay = 5;                              // of one computer; the agent checks it and so does the server
    struct Subject { const char *code, *text; };
    struct Problem {
        std::string at, text;                                      // ISO, and one line
        bool operator==(const Problem &) const = default;
    };
    std::string id;                                                // the computer's own: 16 to 32 hex digits
    std::string at;                                                // when it was asked, by the computer's clock
    std::string subject;                                           // a code of subjects()
    std::string note;                                              // may be empty unless the subject is "other"
    std::vector<Problem> problems;
    // A wish to administer the computer for a time has the subject "rights", which is not in subjects(). The agent fills these in: the
    // account by the system's word, never the window's.
    std::string account;
    std::int64_t minutes = 0;

    static constexpr const char *kRights = "rights";
    static constexpr std::int64_t kLeastMinutes = 15;
    static constexpr std::int64_t kMostMinutes = 7 * 24 * 60;    // that may be asked for; who allows it may give another time
    bool forRights() const { return subject == kRights; }
    static const std::vector<Subject> &subjects();
    static std::string subjectText(std::string_view code);         // "" for one that is not known
    static bool validId(std::string_view id);
    static Problem problemLine(const std::string &at, const std::string &text);   // as one that is taken here
    std::string problem() const;                                   // "" = fine, else "id", "at", "subject", "rights", "note", "note-missing", "problems"
    base::Json toJson() const;
    static std::optional<HelpRequest> read(const base::Json &j);   // null when any of it is not as it should be
    bool operator==(const HelpRequest &) const = default;
};

// What became of a request, by the fleet server's word: shown, and nothing follows from it.
struct UPDRAFT_MODEL_EXPORT HelpState {
    static constexpr std::size_t kMost = 20;
    enum class State { Sent, Taken, Closed };
    std::string id;
    State state = State::Sent;
    std::string at;                                                // since when

    static const char *name(State s);
    static std::optional<State> stateOf(std::string_view name);
    base::Json toJson() const;
    static std::optional<std::vector<HelpState>> read(const base::Json &list);
    static std::string seen(const base::Json &list);               // a short mark of a list, to tell whether there is news; "" for an empty one
    bool operator==(const HelpState &) const = default;
};

} // namespace updraft
