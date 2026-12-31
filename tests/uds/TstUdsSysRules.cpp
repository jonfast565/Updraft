#include "support/AnswerFile.h"
#include "support/Test.h"
#include "updraft/base/Json.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"
#include "updraft/uds/FirewallRule.h"
#include "updraft/uds/SystemRules.h"
#include "updraft/uds/TaskDef.h"

#include <string>
#include <utility>
#include <vector>

namespace reference
{

// The Qt generators SystemRules replaced, kept to compare against on random input.

} // namespace reference

using updraft::base::Json;
using updraft::uds::FirewallRule;
using updraft::uds::SystemRules;
using updraft::uds::TaskDef;

class TstUdsSysRules
{
public:
    // The commands and files that make a firewall rule and a scheduled task on each system, as answers/system-rules.txt
    // has them. Removing a rule has to name what adding it named, also for rules earlier versions made.
    void rulesAndTasksOfEachSystem()
    {
        std::string text;

        for (const auto& [os, program] : std::vector<std::pair<std::string, std::string>>
        {
            { "windows", "C:\\x y\\z.exe" },
            { "macos", "/x y/z" },
            { "linux", "/x y/z" }
        })
        {
            for (const FirewallRule& rule :
                 {
                     FirewallRule
                     {
                         "Acme \"A\"",
                         program,
                         0,
                         "tcp"
                     },
                     FirewallRule
                     {
                         "Acme",
                         program,
                         8080,
                         "udp"
                     },
                     FirewallRule
                     {
                         "Acme",
                         "",
                         80,
                         "tcp"
                     }
                 })
            {
                if (os == "linux" && rule.port > 0)
                {
                    continue; // goes by the tool this computer has: aPortOnLinux()
                }

                std::string note;

                text += "## " + os + ": " + rule.name + ", " + rule.program + ", " + std::to_string(rule.port) + "\n";
                text += "add\n" + lines(SystemRules::firewallAdd(os, rule, &note)) + "note: " + note + "\nremove\n" +
                        lines(SystemRules::firewallRemove(os, rule));
            }
        }

        for (const TaskDef& task :
             {
                 TaskDef
                 {
                     "Acme <&> Sync",
                     "C:\\x y\\z.exe",
                     "--flag \"quoted arg\" 100% $HOME",
                     "logon",
                     "03:00",
                     true
                 },
                 TaskDef
                 {
                     "acme",
                     "/opt/a",
                     "",
                     "boot",
                     "03:00",
                     false
                 },
                 TaskDef
                 {
                     "acme",
                     "/opt/a",
                     " ",
                     "daily",
                     "04:30",
                     true
                 },
                 TaskDef
                 {
                     "acme",
                     "/opt/\u00e9 a",
                     "\"a\"b",
                     "daily",
                     "23:05",
                     false
                 }
             })
        {
            std::string error;

            text += "## task " + task.name + ", " + task.command + " " + task.args + ", " + task.trigger + "\n";
            text += withSlashes(lines(SystemRules::windowsTaskCreate(task))) +
                    lines(SystemRules::windowsTaskDelete(task.name));
            text += SystemRules::launchdTaskPlist(task, &error) + error + "\n";
            text += SystemRules::systemdTaskService(task) + "\n" + SystemRules::systemdTaskTimer(task) + "\n";
        }

        updraft::test::AnswerFile::compare(UDS_ANSWERS "/system-rules.txt", text);
    }

    // Text of a person goes into unit files and shell scripts as one word, whatever is in it.
    void quotedForEachFormat()
    {
        std::string text = "# text, systemd word, systemd text, desktop entry, shell, has control characters\n";

        for (const char* word :
        {
            "", "a", "a b", "\"", "'", "it's", "\\", "$HOME", "100%", "`x`", "a/b", "C:\\x y\\z.exe", "a\tb", "a\nb",
            "\x7f", "\u00a0", "\u00e9\U0001F600", "--flag=\"q r\"", "<&>", ";", "%n $$ \\\\"
        })
        {
            text += Json(word).dump() + "\t" + Json(SystemRules::systemdArg(word)).dump() + "\t" +
                    Json(SystemRules::systemdText(word)).dump() + "\t" +
                    Json(SystemRules::desktopExecArg(word)).dump() + "\t" + Json(SystemRules::shellArg(word)).dump() +
                    "\t" + (SystemRules::hasControlChars(word) ? "yes" : "no") + "\n";
        }

        updraft::test::AnswerFile::compare(UDS_ANSWERS "/quoting.txt", text);
    }

    void timesOfDay()
    {
        for (const char* good : { "00:00", "03:00", "23:59" })
        {
            REQUIRE_MESSAGE(SystemRules::validTime(good), good);
        }

        for (const char* bad : { "", "24:00", "12:60", "3:00", "03:0", "03-00", "+3:00", "03:00 ", "ab:cd" })
        {
            REQUIRE_MESSAGE(!SystemRules::validTime(bad), bad);
        }
    }

    void aPortOnLinux()
    {
        using updraft::base::Process;

        const FirewallRule rule
        {
            "Acme",
            "",
            8080,
            "udp"
        };

        std::string note;
        const std::string add = lines(SystemRules::firewallAdd("linux", rule, &note));
        const std::string remove = lines(SystemRules::firewallRemove("linux", rule));
        if (!Process::findExecutable("ufw").empty())
        {
            UPDRAFT_COMPARE(add, std::string("[\"ufw\",\"allow\",\"8080/udp\"]\n"));
            UPDRAFT_COMPARE(remove, std::string("[\"ufw\",\"delete\",\"allow\",\"8080/udp\"]\n"));
        }
        else if (!Process::findExecutable("firewall-cmd").empty())
        {
            REQUIRE(add.find("--add-port=8080/udp") != std::string::npos);
            REQUIRE(remove.find("--remove-port=8080/udp") != std::string::npos);
        }
        else
        {
            REQUIRE((add.empty() && remove.empty() && !note.empty()));
        }
    }

private:
    // Windows writes a program's path in its own way: "/opt/a" is "\\opt\\a" there.
    static std::string withSlashes(const std::string& text)
    {
#ifdef _WIN32
        REQUIRE(text.find("/opt/") == std::string::npos);
        return updraft::base::Text::replaceAll(text, R"(\\opt\\)", "/opt/");
#else
        return text;
#endif
    }

    static std::string lines(const SystemRules::Commands& commands)
    {
        std::string text;

        for (const auto& command : commands)
        {
            Json words = Json::Array{};

            for (const std::string& word : command)
            {
                words.push(word);
            }

            text += words.dump() + "\n";
        }

        return text;
    }
};

UPDRAFT_CASE(TstUdsSysRules, rulesAndTasksOfEachSystem)
UPDRAFT_CASE(TstUdsSysRules, quotedForEachFormat)
UPDRAFT_CASE(TstUdsSysRules, timesOfDay)
UPDRAFT_CASE(TstUdsSysRules, aPortOnLinux)
