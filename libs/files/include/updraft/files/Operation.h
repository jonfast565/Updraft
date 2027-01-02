// +--------------------------------------------------------------------------------------------------+
// | File:        Operation.h                                                                         |
// | Description: One thing to be done with files of a machine, whoever asked for it.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/files/Export.h"
#include "updraft/files/Places.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::files
{

// One thing to be done with files of a machine, whoever asked for it.
struct UPDRAFT_FILES_EXPORT Operation
{
    static constexpr std::size_t kPaths = 1000;
    static constexpr std::size_t kMaxBytes = 256 * 1024; // as JSON

    enum class Kind : std::uint8_t
    {
        Get,  // from the machine to whoever asked
        Send, // to the machine, into the folder `to`
        Copy, // into the folder `to`
        Move, // the same
        MakeFolder,
        Rename, // to the name `to`, in its folder
        Delete
    };

    Kind kind = Kind::Get;
    std::vector<std::string> paths; // absolute; for Send the names of what comes
    std::string to;
    bool replace = false;    // what is there already
    std::uint64_t bytes = 0; // of a Send, when it is known

    // the machine's own word, not the sender's
    std::uint64_t number = 0;
    std::uint64_t other = 0; // the number the same one has at the other side
    std::string by;          // a person's name
    std::string account;     // theirs
    std::string command;     // the approved command's id, "" = from a session
    std::string within;      // it stays in this folder, whatever else the settings open; "" = what they say
    base::TimePoint asked{};

    bool changes() const { return kind != Kind::Get; }

    bool travels() const { return kind == Kind::Get || kind == Kind::Send; } // needs the other side

    std::string problem() const; // "" when it can be done at all

    // For machines of any system: paths may begin with a place, "{logs}/a" (files::Places). Each fills it in itself.
    std::string problemAnywhere() const;
    std::optional<Operation> filled(const Places::Find& find) const;
    std::optional<Operation> filled(const std::string& system) const; // nothing: it has no such place

    base::Json toJson() const; // what was asked for
    static std::optional<Operation> read(const base::Json& json, std::string* why);
    static std::optional<Operation> readAnywhere(const base::Json& json, std::string* why);

    static const char* name(Kind kind); // "get", "make-folder"
    static std::optional<Kind> kindOf(const std::string& name);

private:
    std::string pathsProblem() const;
    static std::optional<Operation> parse(const base::Json& json, std::string* why); // whatever its paths are
};

} // namespace updraft::files
