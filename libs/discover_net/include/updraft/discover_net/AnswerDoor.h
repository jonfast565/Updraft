// +--------------------------------------------------------------------------------------------------+
// | File:        AnswerDoor.h                                                                        |
// | Description: Where a server takes questions, on a thread of its own.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/discover/Question.h"
#include "updraft/discover_net/Export.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace updraft::discover
{

// Where a server takes questions, on a thread of its own. Only this computer and its own networks get an answer, never
// one that is longer than the question, and no more than a server can sign without noticing.
class UPDRAFT_DISCOVER_NET_EXPORT AnswerDoor
{
public:
    struct Asker
    {
        std::string here;  // this computer's address as the asker reaches it: "192.0.2.10"
        bool self = false; // it is this computer itself
    };

    // "" = not meant, or nothing to say. Called on the door's thread.
    using Handler = std::function<std::string(const Question&, const Asker&)>;

    AnswerDoor();
    ~AnswerDoor();
    AnswerDoor(const AnswerDoor&) = delete;
    AnswerDoor& operator=(const AnswerDoor&) = delete;

    // `port`: 0 = any free one. `onlySelf`: nobody else can reach it at all.
    bool start(std::uint16_t port, bool onlySelf, Handler handler, std::string* err);
    void stop();
    std::uint16_t port() const; // 0 = closed

private:
    class Impl;
    std::unique_ptr<Impl> d;
    base::ThreadHandle m_thread;
};

} // namespace updraft::discover
