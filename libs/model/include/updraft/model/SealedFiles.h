// +--------------------------------------------------------------------------------------------------+
// | File:        SealedFiles.h                                                                       |
// | Description: A machine's files for whoever signed a collect command: signed by the machine for   |
// |              that command, then sealed.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/SealedLetter.h"
#include "updraft/model/SealedOutput.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// A machine's files for whoever signed a collect command: signed by the machine for that command, then sealed.
class UPDRAFT_MODEL_EXPORT SealedFiles
{
public:
    static std::string about(std::string_view command, std::string_view machine);
    static std::string seal(std::string_view command, std::string_view machine, std::string_view archive,
                            const std::vector<std::string>& readers, const SealedOutput::Sign& sign,
                            const SealedLetter::Seed& seed);

    struct UPDRAFT_MODEL_EXPORT Opened
    {
        std::string archive;
        std::string signature;
        std::string signedText;
        bool from(const std::vector<std::string>& machineKeys) const;
    };

    static std::optional<Opened> open(std::string_view command, std::string_view machine, std::string_view sealed,
                                      std::string_view mySecret);
};

} // namespace updraft
