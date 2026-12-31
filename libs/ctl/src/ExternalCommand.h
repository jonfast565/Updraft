// +--------------------------------------------------------------------------------------------------+
// | File:        ExternalCommand.h                                                                   |
// | Description: Vendor installers as release artifacts. updraftctl external add FILE|--url URL      |
// |              --platform P [--type auto|msi|nsis|inno|pkg|qtifw|custom] ...                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Measured.h"
#include "updraft/base/CommandLine.h"
#include "updraft/publish/ExternalInput.h"

#include <optional>
#include <string>
#include <vector>

// Vendor installers as release artifacts.
//   updraftctl external add FILE|--url URL --platform P [--type auto|msi|nsis|inno|pkg|qtifw|custom] ... -o SPEC.json
// writes the description that `release create --external SPEC.json` reads.
class ExternalCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "external"
    // Reads the descriptions into builder inputs. A pinned url without a sha256/size is downloaded once here to measure
    // it.
    static std::optional<std::vector<updraft::publish::ExternalInput>> load(const std::vector<std::string>& specFiles,
                                                                            std::string* why);

private:
    static std::string absolute(const std::string& path);
    static std::optional<Measured> measureUrl(const std::string& url, std::string* why);
    static bool measure(updraft::publish::ExternalInput* input, std::string* why);
    static std::optional<updraft::publish::ExternalInput> read(const std::string& path, std::string* why);
    static std::optional<updraft::base::Json> codes(const std::vector<std::string>& values, std::string* why);
    static updraft::base::Json strings(const std::vector<std::string>& values);
    static updraft::base::CommandLine options();
    static std::optional<updraft::base::Json> installerOf(const updraft::base::CommandLine& p,
                                                          const std::string& typeName, std::string* why);
    static int usage(const updraft::base::CommandLine& line, const std::string& why);
    // The type that was given, or what the file looks like; none after saying why, with the exit code in *code.
    static std::optional<std::string> typeNameOf(const updraft::base::CommandLine& line, const std::string& file,
                                                 int* code);
    static updraft::base::Json description(const updraft::base::CommandLine& line, const std::string& file,
                                           const updraft::base::Json& installer);
    static bool write(const updraft::base::Json& spec, const std::string& output);
};
