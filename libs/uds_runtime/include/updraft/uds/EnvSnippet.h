// +--------------------------------------------------------------------------------------------------+
// | File:        EnvSnippet.h                                                                        |
// | Description: What one product sets in the environment on macOS and Linux, and the generated file |
// |              that holds it: a shell snippet (profile.d) whose second line stores this model as   |
// |              JSON, or a paths.d list of PATH directories.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/uds_runtime/Export.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// What one product sets in the environment on macOS and Linux, and the generated file that holds it: a shell
// snippet (profile.d) whose second line stores this model as JSON, or a paths.d list of PATH directories.
// The file is always regenerated from the model, so Updraft never parses hand-edited shell.
class UPDRAFT_UDS_RUNTIME_EXPORT EnvSnippet
{
public:
    std::map<std::string, std::string> vars;
    std::vector<std::string> append;  // PATH entries after the existing ones
    std::vector<std::string> prepend; // and before them

    bool empty() const { return vars.empty() && append.empty() && prepend.empty(); }

    bool hasPath(const std::string& dir) const;
    void removePath(const std::string& dir);

    // The model from a snippet's "# updraft-model: " line; empty when there is none or it does not parse.
    static EnvSnippet fromShell(std::string_view text);
    std::string toShell(const std::string& productId) const;

    // paths.d: one directory per line (all in `append`).
    static EnvSnippet fromPathsD(std::string_view text);
    std::string toPathsD() const;

private:
    static std::vector<std::string> strings(const base::Json& a);
    static base::Json array(const std::vector<std::string>& v);
    static std::string pathLine(const std::string& dir, bool first);
};

} // namespace updraft::uds
