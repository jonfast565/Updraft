// +--------------------------------------------------------------------------------------------------+
// | File:        DoctorCommand.h                                                                     |
// | Description: updraftctl fleet doctor MACHINE: why a machine does not do what it is told, from    |
// |              what the fleet server knows about it.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>
#include <vector>

// updraftctl fleet doctor MACHINE: why a machine does not do what it is told, from what the fleet server knows about
// it.
class DoctorCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "doctor"

private:
    static bool has(const updraft::base::Json& list, const std::string& text);

    explicit DoctorCommand(updraft::base::CommandLine p)
        : m_p(std::move(p))
    {}

    int look();
    void presence();
    void trust();
    void knowsServer(); // whether an old client may believe it
    void commands();
    void answer(const updraft::base::Json& command);
    void fine(const std::string& text);
    void wrong(const std::string& text, const std::string& todo);
    std::optional<updraft::base::Json> get(const std::string& path, std::string* why) const;
    bool isFor(const updraft::base::Json& targets) const;
    static std::string
    setting(const std::string& code); // what a refusal's code asks of the machine's owner; "" when it is not a setting
    static std::string ago(const std::string& iso);

    updraft::base::CommandLine m_p;
    updraft::base::Json m_machine;
    std::string m_id;
    int m_problems = 0;
    int m_silent = 0;
    int m_missed = 0;
};
