// +--------------------------------------------------------------------------------------------------+
// | File:        Later.h                                                                             |
// | Description: Hands on what a handler answers, whenever that is.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/httpserver/Responder.h"

// Hands on what a handler answers, whenever that is.
struct Later final : updraft::http::Responder::Connection
{
    explicit Later(std::function<void(int, const updraft::base::Json&)> then)
        : m_then(std::move(then))
    {}

    void write(std::string bytes) override;

    void abort() override {}

    bool open() const override { return true; }

private:
    std::function<void(int, const updraft::base::Json&)> m_then;
};
