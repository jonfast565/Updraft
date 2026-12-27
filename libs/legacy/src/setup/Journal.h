// +--------------------------------------------------------------------------------------------------+
// | File:        Journal.h                                                                           |
// | Description: How everything an install changed is put back.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Ground.h"
#include "updraft/base/Json.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// How everything an install changed is put back. What will be changed is on the disk before it is changed, so a
// computer that stops at any point can still go back when it starts again.
class Journal
{
public:
    Journal(Ground& ground, std::string folder)
        : m_ground(ground),
          m_folder(std::move(folder))
    {}

    bool begin(std::string* why);                          // an empty journal; an old one must have been settled before
    bool record(base::Json::Array undo, std::string* why); // undone in reverse

    std::string fresh() const { return m_folder + "/fresh"; } // a file of the new version, before it takes its place

    std::string backup();        // a new path for something that is taken away
    std::string putBack();       // "" or what could not be put back
    bool keep(std::string* why); // from here on nothing goes back
    // Settles what an interrupted install left: true when there was something to put back.
    bool recover(std::string* trouble);

    static base::Json restoreFile(const std::string& path, const std::string& backup)
    {
        return base::Json().set("k", "file").set("p", path).set("b", backup);
    }

    static base::Json removeFile(const std::string& path) { return base::Json().set("k", "new").set("p", path); }

    static base::Json removeFolder(const std::string& path) { return base::Json().set("k", "newdir").set("p", path); }

    static base::Json makeFolder(const std::string& path) { return base::Json().set("k", "dir").set("p", path); }

    static base::Json moveBack(const std::string& from, const std::string& to)
    {
        return base::Json().set("k", "move").set("p", from).set("b", to);
    }

    static base::Json mode(const std::string& path, int mode)
    {
        return base::Json().set("k", "mode").set("p", path).set("m", mode);
    }

    static base::Json value(const std::string& key, const std::string& name, const std::optional<RegValue>& before);

    static base::Json key(const std::string& key, bool existed)
    {
        return base::Json().set("k", existed ? "key" : "newkey").set("p", key);
    }

private:
    std::string path(const char* kind, int n) const;

    std::string kept() const { return m_folder + "/kept"; }

    int count() const; // how many records there are
    std::string undo(const base::Json& item);
    void undoAll(const base::Json& items, std::vector<std::string>* failed); // the last one first
    bool undoRegistry(const std::string& kind, const base::Json& item);
    static std::string bytes(const std::string& hex);
    void clear();
    Ground& m_ground;
    std::string m_folder;
    int m_records = 0;
    int m_backups = 0;
};

} // namespace updraft::legacy
