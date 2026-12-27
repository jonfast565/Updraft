// +--------------------------------------------------------------------------------------------------+
// | File:        Collector.h                                                                         |
// | Description: Asks the fleet server for everything a Report needs, a few requests at a time, and  |
// |              keeps the machines' output in a TextStore.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Report.h"
#include "updraft/results/Row.h"
#include "updraft/results/Sources.h"
#include "updraft/results/TextStore.h"
#include "updraft/rollout/Plan.h"

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace updraft::results
{

// Asks the fleet server for everything a Report needs, a few requests at a time, and keeps the machines' output in a
// TextStore. One poll() is one round; the caller decides when to ask again. Output is fetched once, when a machine has
// finished. A round that fails changes nothing: the last report stays and problem() says what went wrong, so a server
// that restarts is simply asked again. Encrypted output is opened by the Get (sealed_script::PageReader), which says in
// "sealed" how that went. A command that the server calls automatic, or whose output is clear text, is asked for as it
// was signed, and Automatic decides.
class UPDRAFT_RESULTS_EXPORT Collector
{
public:
    using Reply = std::function<void(int status, const base::Json& body)>; // status 0: no answer
    using Get = std::function<void(const std::string& path, Reply done)>;  // may answer at once or later, on one thread
    using Automatic =
        std::function<bool(const std::string& command, const base::Json& envelope)>; // PageReader::automatic

    struct Request
    {
        std::vector<std::string> commands;
        std::optional<rollout::Plan> plan; // a staged rollout: its commands, or its version's installs
        bool output = true;                // false: the outcomes only
    };

    static constexpr int kParallel = 6;

    Collector(Get get, Request request, Automatic automatic = {}); // without the last nothing counts as automatic
    ~Collector();
    Collector(const Collector&) = delete;
    Collector& operator=(const Collector&) = delete;

    void openAgain(); // a key was added: ask once more for what could not be opened or checked
    void poll();      // nothing while a round is under way

    bool busy() const { return m_busy; }

    int rounds() const { return m_rounds; } // finished ones

    // After the outcomes of a round are known, after each machine's output, and at the end of the round.
    std::function<void()> onChanged;
    std::function<void()> onRound;

    const Report& report() const { return m_report; }

    const std::shared_ptr<TextStore>& texts() const { return m_texts; }

    const Request& request() const { return m_request; }

    const std::string& problem() const { return m_problem; }

    bool refused() const { return m_refused; } // asking again will not help: the token or the command is wrong

private:
    struct Task
    {
        std::string path;
        Reply done;
    };
    struct Fetch;

    static std::string keyOf(const Row& r);
    static std::string escape(const std::string& s);

    void failed(int status);
    void ask(std::string path, Reply done, bool first = false); // first: before the ones waiting
    void next();
    void askInstalls();
    std::pair<std::string, std::string> installOf(const std::string& id, const base::Json& answer) const;
    void outcomes();
    void readReport();
    void fillIn(std::size_t index);
    void askWhoApproved(); // each marked command that was not looked at yet
    void askWhoApproved(const std::string& command);
    void outputs();
    void over();
    void findLog(std::size_t row);
    void takeInstalls(std::size_t row, const std::string& machine, int status, const base::Json& b);
    void page(const std::shared_ptr<Fetch>& f);
    void look(const std::shared_ptr<Fetch>& f);
    static std::string outputPath(const Row& r, bool automatic);
    void finished(const std::shared_ptr<Fetch>& f, bool ok, bool truncated, bool removed);
    static Row::Text sealedText(const std::string& note, bool nothing, bool truncated);

    void changed()
    {
        if (onChanged)
        {
            onChanged();
        }
    }

    Get m_get;
    Request m_request;
    Automatic m_isAutomatic;
    std::shared_ptr<TextStore> m_texts = std::make_shared<TextStore>();
    Report m_report;
    std::string m_problem;
    bool m_busy = false;
    bool m_refused = false;
    bool m_failed = false;
    bool m_openAgain = false;
    int m_rounds = 0;
    int m_inFlight = 0;
    std::deque<Task> m_tasks;
    std::function<void()> m_then; // what follows once every request of this step is answered
    Sources m_sources;

    struct Got
    {
        Row::Text text;
        bool part;
        std::string out;
        std::string err;
    };

    std::map<std::size_t, Row::Text> m_wanted; // rows whose output is on its way, and what it will count as
    std::set<std::string> m_marked;            // commands that the server calls automatic
    std::map<std::string, bool>
        m_automatic; // whether they are, once that was looked at: then the server opens what they wrote
    std::map<std::string, Got> m_got; // "command/machine" -> its output
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::results
