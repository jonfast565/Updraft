// +--------------------------------------------------------------------------------------------------+
// | File:        Cli.h                                                                               |
// | Description: What a person can ask for (kUsage in Cli.cpp).                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Engine.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/ProductStatus.h"
#include "updraft/legacy/View.h"
#include "updraft/legacy/Waiting.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// What a person can ask for (kUsage in Cli.cpp). The Windows and Mac OS X clients take them from
// the command line, the Mac OS 9 client from its window. Every run reads the settings and the records again.
class UPDRAFT_LEGACY_EXPORT Cli
{
public:
    // The client that does this runs beside the one that is replaced, whose turn it still is.
    static bool takesOver(std::string_view verb) { return verb == "take-over" || verb == "replace"; }

    // NotSaved: `settings` or `join` changed nothing. Busy, NoAccess and Exposed come from the programs, before or
    // after the engine: then the status file is an old one.
    enum Exit
    {
        Ok = 0,
        Failed = 1,
        Usage = 2,
        Busy = 3,
        NoAccess = 4,
        Exposed = 5,
        NotSaved = 6,
        News = 7 // `watch`, which the programs have: it is time for a check
    };

    static const char* explain(int code); // one sentence for a window about those three, else ""

    // `folder` holds config.jsn (the owner's settings) and the client's own files.
    Cli(Host& host, std::string folder)
        : m_host(host),
          m_folder(std::move(folder))
    {}

    int run(const std::vector<std::string>& args);
    Waiting hear();     // asks the fleet server whether there is a reason to run "check" (Watch)
    bool isDue() const; // something planned wants "check" now, whatever the server says
    bool plans() const; // or will, later
    void refresh();     // reads the records again when another program of this client has written them
    // "is-version 1.2.0": the client before asks this one whether it runs. Answered first of all, as that client is
    // still at work.
    static bool answersVersion(const std::vector<std::string>& args, int* code);

    // "stop-files 12": an operation with files, or 0 for whoever has them open. Answered like that, too: the client at
    // work hears of it.
    static bool stopsFiles(Host& host, const std::string& folder, const std::vector<std::string>& args, int* code);

    static std::string
    commandLine(const std::vector<std::string>& words); // for Windows, which starts programs with one line of text

    std::vector<ProductStatus> products() const { return m_engine ? m_engine->status() : std::vector<ProductStatus>(); }

    const std::string& error() const { return m_error; }

    View view() const { return View::of(m_engine ? &*m_engine : nullptr, m_error, m_checked, m_host.charset()); }

    std::string output() const; // for a person

private:
    // First: before the check, which shows what became of it. After: it needs to know what is on offer.
    // Alone: whatever the check says, and nothing installs because of it.
    enum class Order
    {
        First,
        After,
        Alone
    };

    struct Verb
    {
        const char* name;
        std::size_t words;
        Order order;
        bool (*act)(Engine&, const std::vector<std::string>&, std::string*);
    };

    static const Verb* find(const std::vector<std::string>& args);
    int work(const std::vector<std::string>& args);
    int checkWith(const Verb& verb, const std::vector<std::string>& args,
                  const std::string& about); // `about`: what a problem's text begins with
    void obeyAndTalk();
    int change(const std::vector<std::string>& args);
    bool open(bool starting, bool takesOver = false);
    bool openAndTalk(); // to the fleet server, and again with the settings it had
    bool check();

    int fail(std::string why, int code = Failed)
    {
        m_error = std::move(why);
        return code;
    }

    std::string softwareList() const;
    static std::string oneLine(const std::string& s);
    static std::string quoted(const std::string& word);

    Host& m_host;
    std::string m_folder;
    std::unique_ptr<Engine> m_engine;
    std::string m_error;
    bool m_listsSoftware = false; // output() is the catalogue
    std::string m_checked;        // when this run read the policy; "" = it did not
};

} // namespace updraft::legacy
