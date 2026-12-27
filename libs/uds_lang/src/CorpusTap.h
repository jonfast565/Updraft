// +--------------------------------------------------------------------------------------------------+
// | File:        CorpusTap.h                                                                         |
// | Description: The compile as the corpus recorder keeps it (a custom reader is wrapped so what it  |
// |              returns is kept too).                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/CompileResult.h"

#include <cstdlib>
#include <map>
#include <memory>

namespace updraft::uds
{

// The compile as the corpus recorder keeps it (a custom reader is wrapped so what it returns is kept too).
class CorpusTap
{
public:
    explicit CorpusTap(const CompileOptions& o);

    const CompileOptions& options() const { return m_options; }

    void record(const std::string& name, std::string_view source, const CompileOptions& given,
                const CompileResult& r) const;

private:
    CompileOptions m_options;
    std::shared_ptr<std::map<std::string, std::optional<std::string>>> m_reads =
        std::make_shared<std::map<std::string, std::optional<std::string>>>();
};

} // namespace updraft::uds
