// +--------------------------------------------------------------------------------------------------+
// | File:        ViewerSession.h                                                                     |
// | Description: The console's side: looks around on the machine's disk, asks for operations and     |
// |              watches all of its queue.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/file_session/Export.h"
#include "updraft/file_session/MutexLatch.h"
#include "updraft/file_session/Transfers.h"
#include "updraft/files/Exchange.h"
#include "updraft/files/Listed.h"
#include "updraft/files/Messages.h"
#include "updraft/files/Wire.h"
#include "updraft/session/ViewerLine.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace updraft::file_session
{

// The console's side: looks around on the machine's disk, asks for operations and watches all of its queue. Events come
// on the session's threads.
class UPDRAFT_FILE_SESSION_EXPORT ViewerSession
{
public:
    using Messages = files::Messages;

    struct Options
    {
        std::string session;
        std::string machineId;
        sealed::Handshake::KeyPair keys; // the one the grant names
        std::string expectedKey;         // as ViewerLine's
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };

    struct Events
    {
        std::function<void(const std::string& machineKey, const std::string& code, bool known)> answered;
        std::function<void(const Messages::Welcome&)> welcome;
        std::function<void(const Messages::Paged&, const std::string& code)> paged;
        std::function<void(const Messages::Present&)> present;
        std::function<void(const Messages::Measured&, const std::string& code)> measured;
        std::function<void(const Messages::Inspected&, const std::string& code)> inspected;
        std::function<void(const Messages::Part&, const std::string& code)> part;
        std::function<void(const Messages::Found&)> found;
        std::function<void(std::uint32_t id, const std::string& code)> searched; // all, or as far as it says
        std::function<void(std::uint32_t id, const std::string& code)> done;     // of add() and alter()
        std::function<void(const std::vector<files::Listed>&, bool all)> rows;   // that changed; all: others are gone
        std::function<void(const std::string& reason)> ended;
    };

    // `transfers` outlives it.
    ViewerSession(std::unique_ptr<sealed::Link> link, Options options, Transfers& transfers, Events events);
    ~ViewerSession();
    ViewerSession(const ViewerSession&) = delete;
    ViewerSession& operator=(const ViewerSession&) = delete;

    void start() { m_line.start(); }

    void end() { m_line.end("ended-by-viewer"); }

    void confirm() { m_line.confirm(); }

    // Any thread. Before the welcome nothing is sent, and the number is 0.
    std::uint32_t page(Messages::Page question); // its `id` is given here
    std::uint32_t there(const std::vector<std::string>& paths);
    std::uint32_t inspect(const std::string& path);
    std::uint32_t peek(const std::string& path, std::uint64_t at, std::uint32_t most);
    // Folder "": everywhere; text "": no longer. The search for folders only goes on beside the other one.
    std::uint32_t find(const std::string& folder, const std::string& text, bool folders = false);
    std::uint32_t measure(const std::vector<std::string>& paths);
    // `mine`: for Send the files of this computer, for Get the folder they go to
    std::uint32_t add(const files::Operation& op, const std::vector<std::string>& mine = {});
    std::uint32_t alter(std::uint64_t number, Messages::Change change);

    double roundTripMs() const { return m_line.roundTripMs(); }

private:
    struct Carrier;

    struct Asked
    {
        files::Operation op;
        std::vector<std::string> mine;
    };

    session::ViewerLine::Events events();
    void received(const std::string& plain);
    std::uint32_t number(); // for a question; 0: not now
    void on(const Messages::Welcome& m);
    void on(const Messages::Paged& m, std::size_t size);
    void on(const Messages::Present& m);
    void on(const Messages::Measured& m);
    void on(const Messages::Inspected& m);
    void on(const Messages::Part& m, std::size_t size);
    void on(const Messages::Done& m);
    void on(const Messages::Rows& m);
    void settle(const std::vector<files::Listed>& rows, bool all);
    void leave();

    Transfers& m_transfers;
    Events m_events;
    std::shared_ptr<Carrier> m_carrier;
    std::mutex m_lock;
    bool m_live = false;
    std::uint32_t m_last = 0;
    std::map<std::uint32_t, Messages::Paged> m_pages;
    std::map<std::uint32_t, Messages::Present> m_there;
    std::map<std::uint32_t, Messages::Measured> m_measures;
    std::map<std::uint32_t, Messages::Inspected> m_inspects;
    std::map<std::uint32_t, Messages::Part> m_parts;
    std::set<std::uint32_t> m_finds;
    std::map<std::uint32_t, Asked> m_adds; // that the machine has no number for yet
    std::vector<files::Listed> m_rows;     // of a list whose end is still to come; the link's thread only
    session::ViewerLine m_line;
};

} // namespace updraft::file_session
