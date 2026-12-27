// +--------------------------------------------------------------------------------------------------+
// | File:        RulesCommand.h                                                                      |
// | Description: updraftctl fleet rules ...: checks a rule file, sends it to the server, or makes    |
// |              one from downloaded OSV records.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/osv/Record.h"
#include "updraft/osv/VulnRule.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet rules ...: checks a rule file, sends it to the server, or makes one from downloaded OSV records.
class RulesCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "rules"

private:
    static int usage(const std::string& why = {});

    static int reference(const std::vector<std::string>& args);
    static int check(const std::vector<std::string>& args);
    static int put(const std::vector<std::string>& args);
    static int fromOsv(const std::vector<std::string>& args);

    // The file's rules as the server stores them; nullopt after printing what is wrong with it.
    static std::optional<updraft::base::Json> compiled(const std::string& file);
    // `mine` in place of the server's rules with the same ids (whose fix scripts stay), or added to them.
    static updraft::base::Json merged(const updraft::base::Json& theirs, const updraft::base::Json& mine,
                                      int* replaced);
    // `mine` with what the server's rule has and the text of a rule has no word for.
    static updraft::base::Json withKept(updraft::base::Json mine, const updraft::base::Json& old);
    // The records of files and folders that name one of the packages, the newest of each id.
    static bool readRecords(const std::vector<std::string>& paths, const std::vector<std::string>& packages,
                            std::map<std::string, updraft::osv::Record>* out, std::string* why);
    static bool readFolder(const std::string& path, const std::vector<std::string>& packages,
                           std::map<std::string, updraft::osv::Record>* out, std::string* why);
    static updraft::base::CommandLine osvOptions();
    // What --package or --product names; false for a product without its name on machines.
    static bool addSubjects(const updraft::base::CommandLine& line, bool product,
                            std::vector<updraft::osv::VulnRule::Subject>* subjects);
    static std::vector<updraft::osv::Record> takeAll(std::map<std::string, updraft::osv::Record>* found,
                                                     std::string* newest);
    static bool readFile(const std::string& path, const std::vector<std::string>& packages,
                         std::map<std::string, updraft::osv::Record>* out, std::string* why);
};
