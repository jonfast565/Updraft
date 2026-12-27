// +--------------------------------------------------------------------------------------------------+
// | File:        FakeMachine.h                                                                       |
// | Description: A machine with a made-up list of services that records what it is told to do with   |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/LogFilter.h"
#include "updraft/manage/Machine.h"

using namespace updraft;

struct FakeMachine : manage::Machine
{
    std::vector<manage::Service>& all;
    std::vector<std::string>& told;
    std::string& trouble;

    FakeMachine(std::vector<manage::Service>& a, std::vector<std::string>& t, std::string& w)
        : all(a),
          told(t),
          trouble(w)
    {}

    Found<manage::Service> services() override { return { "", all }; }

    Found<manage::Process> processes() override { return {}; }

    Found<std::string> sources() override { return {}; }

    std::string end(std::uint64_t, std::uint64_t, bool) override { return {}; }

    std::string log(const manage::LogFilter&, const Sink&) override { return {}; }

    std::string act(manage::ServiceOp op, const std::string& name) override;
};
