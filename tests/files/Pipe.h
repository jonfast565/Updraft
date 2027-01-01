// +--------------------------------------------------------------------------------------------------+
// | File:        Pipe.h                                                                              |
// | Description: A courier that has what is given to it in memory: one machine gives, another takes. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Courier.h"

#include <deque>
#include <mutex>
#include <string>
#include <vector>

// A courier that has what is given to it in memory: one machine gives, another takes. Any thread.
class Pipe : public updraft::files::Courier
{
public:
    struct Stand
    {
        std::vector<updraft::files::Item> items;
        bool offered = false;
        bool asked = false;
        std::size_t item = 0;
        std::uint64_t at = 0;
        std::deque<updraft::files::Piece> pieces;
        bool over = false;
    };

    std::shared_ptr<Incoming> incoming(const updraft::files::Operation& operation) override;
    std::shared_ptr<Outgoing> outgoing(const updraft::files::Operation& operation) override;

    std::mutex lock;
    Stand stand;
    int breakAfter = -1; // so many pieces, and then the other side is away
    bool spoil = false;  // changes a byte on the way
    std::size_t lastFrom = 0;
    std::uint64_t lastAt = 0;
};
