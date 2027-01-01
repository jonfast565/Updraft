// +--------------------------------------------------------------------------------------------------+
// | File:        Place.h                                                                             |
// | Description: A name in an open folder: where a file operation happens.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <vector>

#ifndef _WIN32
#include <deque>
#include <sys/stat.h>
#endif

namespace updraft::base
{

// A name in an open folder: where a file operation happens. An administrator's process often writes into folders other
// people can write, and there a link planted anywhere in the path would lead it elsewhere (/etc, another program).
// While guarded, the way to the folder is walked step by step from "/" through open folders, so nothing can be swapped
// on the way, and a link is followed only if root made it in a folder nobody else can write (/tmp and /var on a Mac).
// Unguarded, it is the plain path: people's own processes see their own links as ever.
class UPDRAFT_BASE_EXPORT Place
{
public:
    static bool guarded();              // root (Windows: an elevated process), or a test that asks for it
    static void guardForTests(bool on); // as if this process were root and its user somebody else

#ifdef _WIN32
    // "" or why the way to `path` can't be trusted: a junction or link in a folder ordinary users can write. Looked at
    // before the operation, by path: somebody very quick can still swap a folder in between (docs/SECURITY-AUDIT.md).
    static std::string refusal(const std::string& path, bool always = false); // always: whoever this process is
#else
    enum class Missing
    {
        Fail,
        Create
    };
    enum class LastLink
    {
        Keep,
        Follow
    }; // the name itself, when it is a link: the link, or what it points to

    // Always: guarded, whoever this process is. For what somebody elsewhere asks for.
    enum class Care
    {
        AsUser,
        Always
    };

    Place(const std::string& path, Missing folders = Missing::Fail, LastLink last = LastLink::Keep,
          Care care = Care::AsUser);
    ~Place();
    Place(const Place&) = delete;
    Place& operator=(const Place&) = delete;

    bool ok() const { return m_why.empty(); }

    const std::string& why() const { return m_why; }

    int error() const { return m_error; } // errno of why(), ELOOP for a link that isn't followed

    int folder() const { return m_folder; } // for the ...at() calls

    const char* name() const { return m_name.c_str(); }

    bool look(struct stat* st) const; // of the name itself, a link included

    bool othersCanWrite() const { return m_open; } // guarded only: whoever is not root can change this folder

    int openRead() const; // -1 and errno; never waits for a pipe, and takes no link while guarded
    static int openFolder(const std::string& path);                          // the folder itself
    static bool makeFolder(const std::string& path, std::string* why);       // with its parents; fine when it is there
    static std::vector<std::string> list(const std::string& path, bool* ok); // names in it, without . and ..
    static bool rootOnly(const struct stat& st);                             // owned by root and nobody else may write
    // The permissions a copy gets. Set-id bits only if the original is root's: the copy is, so a user's would make it
    // root's.
    static int copiedMode(const struct stat& st);

private:
    bool walk(const std::string& path, Missing folders, LastLink last);
    bool step(const std::string& part, Missing folders);
    bool mayFollow(const struct stat& link) const;
    // Puts what the link leads to in front of the parts still to go.
    bool follow(const std::string& part, const struct stat& link, std::deque<std::string>* parts, int* links);
    bool fail(const std::string& why);
    void enter(int fd);

    int m_folder;
    bool m_open = false;
    bool m_careful = false;
    int m_error = 0;
    std::string m_name;
    std::string m_why;
    std::string m_path;
#endif
};

} // namespace updraft::base
