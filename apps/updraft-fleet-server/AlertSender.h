// +--------------------------------------------------------------------------------------------------+
// | File:        AlertSender.h                                                                       |
// | Description: Hands messages to the mail server or the webhook, one after the other on a thread   |
// |              of its own: a server that hangs holds up neither a request nor the database.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/AlertSettings.h"
#include "updraft/mail/Message.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

// Hands messages to the mail server or the webhook, one after the other on a thread of its own: a server that hangs
// holds up neither a request nor the database. It tries once; who gave it the message decides about another try.
class AlertSender
{
public:
    struct Options
    {
        std::string caFile;                         // tests: instead of the system's certificates
        std::chrono::milliseconds timeout{ 45000 }; // for one message
    };

    struct Job
    {
        updraft::fleet::AlertSettings to;
        bool webhook = false; // else by mail
        updraft::mail::Message mail;
        std::string body;       // of the webhook
        bool waitedFor = false; // somebody looks at the form: no longer than their console waits
        std::function<void(const std::string& why)>
            done; // on the sender's thread; "" = it was taken. Not called once the sender goes away
    };

    explicit AlertSender(Options o)
        : m_opt(std::move(o))
    {}

    ~AlertSender();
    AlertSender(const AlertSender&) = delete;
    AlertSender& operator=(const AlertSender&) = delete;

    bool send(Job j); // any thread; false when too many wait

private:
    void run();
    std::string deliver(const Job& j);
    std::string post(const Job& j);
    bool stopping();

    Options m_opt;
    std::mutex m_lock; // the three below
    std::condition_variable m_wake;
    std::deque<Job> m_jobs;
    bool m_stop = false;
    std::thread m_thread;
};
