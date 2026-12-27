// +--------------------------------------------------------------------------------------------------+
// | File:        LiveClient.h                                                                        |
// | Description: The client end of the live channel in a test, with waits until what it expects has  |
// |              happened.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/live/Line.h"

#include <cmath>
#include <cstring>

using namespace updraft;
using namespace updraft::live;
using namespace std::chrono_literals;

class LiveClient
{
public:
    explicit LiveClient(const std::string& url, std::vector<Transport> transports = Transports::all(),
                        std::string token = "tok", std::string machine = {});

    ~LiveClient() { line.reset(); }

    void start(std::vector<std::string> topics = { "a", "b" });

    bool until(const std::function<bool()>& f, std::chrono::milliseconds most = 6s);

    void run(std::chrono::milliseconds time);

    io::EventLoop loop;
    io::CurlHttpClient http{ loop };
    Line::Options options;
    std::string about;
    Topics got;
    std::vector<int> waits;
    int heard = 0;
    int breaks = 0;
    int refused = 0;
    std::unique_ptr<Line> line;
};
