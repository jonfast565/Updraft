// +--------------------------------------------------------------------------------------------------+
// | File:        LiveChannel.h                                                                       |
// | Description: The live channel of agents (/v1/live) and consoles (/admin/live): what there is to  |
// |              hear of, and its versions.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandQueue.h"
#include "EntryTopics.h"
#include "LiveChannelAsks.h"
#include "updraft/live_server/Hub.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

// The live channel of agents (/v1/live) and consoles (/admin/live): what there is to hear of, and its versions. Neither
// is told more than that something changed. An agent's are "commands", "settings", "help" and "trust": it then reports,
// and gets them as ever; and "updates": it then checks for updates, as it does on its timer. A
// console's are the lists it shows and what it has open:
//
//   machines, compliance, fleet, rules, commands, pending, record, settings, help, machine:<id>, installs:<machine>,
//   command:<id>
//
// The versions of a console's topics count this run's changes, so after a restart everything is news once.
class LiveChannel
{
public:
    using Json = updraft::base::Json;

    struct Access
    {
        std::mutex& lock; // the server's: the queue and `mayRead` are used under it
        const CommandQueue& queue;
        std::function<bool(const std::string& account, const std::string& session)>
            mayRead;                                            // whether a console may go on
        std::function<bool(const std::string& machine)> isOpen; // whether a machine may
        std::function<std::string(const std::string& machine, const std::vector<std::string>& groups, const Json& seen)>
            settings; // "" = nothing new
        std::function<std::string(const std::string& machine)>
            help; // the mark of what became of its requests (HelpState::seen)
        std::function<std::string(const std::string& machine, const Json& seen)>
            updates; // "" = nothing new for it in the update folder (UpdateNews)
        std::function<std::string(const std::string& seen)> trust;
    };

    LiveChannel(updraft::live::Hub::Options options, Access access);

    void serveAgent(const updraft::http::ResponderPtr& s, const updraft::http::Request& r,
                    const std::string& machine); // it proved to be that one
    void serveConsole(const updraft::http::ResponderPtr& s, const updraft::http::Request& r, const std::string& account,
                      const std::string& session);

    // Under the server's lock, all of these.
    // For a machine without a line, which says hello in `fields` each time it asks: {"waiting": topic -> version,
    // "again": seconds until it may ask once more}; null when it may not.
    Json asked(const std::string& machine, const Json& fields);
    void queued(const updraft::fleet::Command& c); // agents it is for hear of it
    void reported(const std::string& machine,
                  const Json& report); // a report was taken: what the agent has seen, what consoles may show
    void changed(std::initializer_list<std::string> topics);

    void machineChanged()
    {
        changed({ "machines" });
        m_hub.changed("agent");
    } // one was shut out: its line closes

    void settingsChanged()
    {
        changed({ "settings" });
        m_hub.changed("agent");
    }

    void helpChanged()
    {
        changed({ "help" });
        m_hub.changed("agent");
    }

    void updatesChanged() { m_hub.changed("agent"); }

    void recheck() { m_hub.changed("console"); } // someone signed out, or an account changed

    std::string transportOf(const std::string& machine) const; // "" = this machine has no line

    std::size_t agents() const { return m_hub.count("agent"); }

private:
    static const EntryTopics& topicsOf(const std::string& type);

    std::optional<updraft::live::Hub::Now> agentNow(const updraft::live::Hub::Who& who,
                                                    const updraft::live::Hello& h) const;
    std::optional<updraft::live::Hub::Now> consoleNow(const updraft::live::Hub::Who& who,
                                                      const updraft::live::Hello& h) const;
    std::string version(const std::string& topic) const;
    void bump(const std::string& topic);

    Access m_access;
    LiveChannelAsks m_asks;
    std::string m_run;
    static constexpr std::size_t kMostTopics = 50000;
    std::map<std::string, std::uint64_t> m_versions; // topics changed in this run
    updraft::live::Hub m_hub;                        // last: its thread uses the rest
};
