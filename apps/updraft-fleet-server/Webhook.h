// +--------------------------------------------------------------------------------------------------+
// | File:        Webhook.h                                                                           |
// | Description: Posts JSON bodies to one URL, in order, one at a time.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>

// Posts JSON bodies to one URL, in order, one at a time. Each carries X-Updraft-Signature: "sha256=" and the hex
// HMAC-SHA256 of the exact body, keyed with the shared secret. An answer of 2xx delivers it; no answer, 408, 429 and
// 5xx are tried again with growing pauses; anything else, a redirect included, drops it. The queue is bounded: when it
// is full the oldest waiting body is dropped. Runs on the scheduler's thread only.
class Webhook
{
public:
    struct Options
    {
        std::string url;
        std::string secret;
        std::size_t queue = 1000;
        int attempts = 12;                                      // per body; with these pauses about 20 minutes
        std::chrono::milliseconds firstPause{ 1000 };           // doubled after each failure...
        std::chrono::milliseconds longestPause{ 300000 };       // ...up to here, and kept until something is delivered
        std::chrono::milliseconds timeout{ 15000 };             // for a whole request, however slowly the answer comes
        std::function<void(const std::string& reason)> dropped; // a body was given up
        std::function<void()> delivered;                        // the receiver has one
    };

    static constexpr std::size_t kMinSecret = 16;

    Webhook(updraft::io::Scheduler& scheduler, updraft::io::HttpClient& http, Options o);
    ~Webhook();
    Webhook(const Webhook&) = delete;
    Webhook& operator=(const Webhook&) = delete;

    // "" when the settings are usable: https, or http to localhost, 127.0.0.1 or [::1]; no user name in the address; a
    // secret of at least kMinSecret bytes. The reason never repeats the address (it may hold a token).
    static std::string problem(const std::string& url, const std::string& secret);
    static std::string signature(const std::string& body, const std::string& secret);

    void post(std::string body);

    std::size_t waiting() const { return m_queue.size(); }

private:
    enum class Verdict
    {
        Delivered,
        Again,
        Drop
    };
    static Verdict judge(int status, bool networkError);
    void sendNext();
    void ended(std::uint64_t sending, int status, bool networkError);
    void drop(const std::string& reason);

    updraft::io::Scheduler& m_scheduler;
    updraft::io::HttpClient& m_http;
    Options m_opt;
    updraft::io::Timer m_pause;
    updraft::io::Timer m_deadline;
    std::deque<std::string> m_queue; // the front one is being sent while m_busy
    std::shared_ptr<updraft::io::HttpCall> m_call;
    std::chrono::milliseconds m_nextPause;
    int m_tries = 0;
    bool m_busy = false;
    std::uint64_t m_sending = 0; // which send is under way: a late end of an earlier one is ignored
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
