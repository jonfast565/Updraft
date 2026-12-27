// +--------------------------------------------------------------------------------------------------+
// | File:        Machine.h                                                                           |
// | Description: A machine with a key of its own.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/certs/EnrolledMachine.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace updraft;

// A machine with a key of its own.
struct Machine
{
    using Standing = certs::EnrolledMachine::Standing;

    std::string id;
    base::Crypto::KeyPair key = base::Crypto::generateKeyPair();

    explicit Machine(std::string name)
        : id(std::move(name))
    {}

    base::Json entry(std::vector<std::string> groups = {}) const;

    certs::EnrolledMachine joined(Standing s = Standing::Vouched) const;
};
