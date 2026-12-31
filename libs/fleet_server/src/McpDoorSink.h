// +--------------------------------------------------------------------------------------------------+
// | File:        McpDoorSink.h                                                                       |
// | Description: Keeps what a handler answers.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Responder.h"

// Keeps what a handler answers.
struct McpDoorSink final : updraft::http::Responder::Connection
{
    std::string out;

    void write(std::string bytes) override { out += bytes; }

    void abort() override {}

    bool open() const override { return true; }
};
