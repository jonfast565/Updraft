// +--------------------------------------------------------------------------------------------------+
// | File:        OutputLines.h                                                                       |
// | Description: Splits the installer's output into lines for Host::line and keeps its last          |
// |              kMaxCapture bytes for the error message.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/ExternalInstaller.h"

namespace updraft::agent
{

// Splits the installer's output into lines for Host::line and keeps its last kMaxCapture bytes for the error message.
class OutputLines
{
public:
    explicit OutputLines(const ExternalInstaller::Host& host)
        : m_host(host)
    {}

    void add(std::string_view b);

    const std::string& tail() const { return m_tail; }

private:
    const ExternalInstaller::Host& m_host;
    std::string m_pending;
    std::string m_tail;
};

} // namespace updraft::agent
