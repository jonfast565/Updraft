// +--------------------------------------------------------------------------------------------------+
// | File:        Relay.h                                                                             |
// | Description: A command queue holding an approved command, to which results and chunks of output  |
// |              are sent.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../libs/server_stores/src/CommandQueue.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"

#include <memory>
#include <string>

using namespace updraft;

struct Relay
{
    static inline const std::string kMachine = "00112233aabbccdd";

    std::unique_ptr<db::Database> db;
    std::unique_ptr<CommandQueue> q;
    std::string id;

    bool init();

    // Another signed command for kMachine; returns its id.
    std::string add(fleet::CommandAction action, std::int64_t serial, const std::string& product = {},
                    const std::string& version = {}) const;

    bool result(const std::string& command, const std::string& outcome, bool final, const std::string& now) const;

    bool chunk(std::int64_t seq, const std::string& stream, const std::string& data) const;

    updraft::base::Json page(std::int64_t after) const { return *q->results().output(id, kMachine, after); }
};
