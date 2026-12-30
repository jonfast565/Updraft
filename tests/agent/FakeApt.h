// +--------------------------------------------------------------------------------------------------+
// | File:        FakeApt.h                                                                           |
// | Description: A folder of fake tools.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"

#include <filesystem>
#include <string>
#include <vector>

namespace updraft::test
{

// A folder of fake tools. `mode` (a file) makes apt-get succeed, fail, report a lock, succeed without installing, or
// wait until it says something else (hold).
class FakeApt
{
public:
    FakeApt()
    {
        const std::string text = m_dir.path();

        tool(
            "apt-get",
            "echo \"$@\" >> " + text +
                "/log\n"
                "mode=$(cat " +
                text +
                "/mode 2>/dev/null)\n"
                "[ \"$mode\" = lock ] && { echo 'E: Could not get lock /var/lib/dpkg/lock-frontend' >&2; exit 100; }\n"
                "[ \"$mode\" = fail ] && { echo 'E: Unable to locate package' >&2; exit 100; }\n"
                "[ \"$mode\" = sleep ] && sleep 5\n"
                "while [ \"$mode\" = hold ]; do sleep 0.05; mode=$(cat " +
                text +
                "/mode 2>/dev/null); done\n"
                "case \"$*\" in *-s*remove*)\n"
                "  [ \"$mode\" = odd ] && { echo what; exit 0; }\n"
                "  gone=; on=; for a; do [ -n \"$on\" ] && gone=\"$gone $a $(cat " +
                text +
                "/needs.$a 2>/dev/null)\"; [ \"$a\" = remove ] && on=1; done\n"
                "  gone=$(printf '%s\\n' $gone | sort -u)\n"
                "  echo \"0 upgraded, 0 newly installed, $(echo \"$gone\" | wc -l | tr -d ' ') to remove and 0 not upgraded.\"\n"
                "  for a in $gone; do echo \"Remv $a [1]\"; done; exit 0;; esac\n"
                // as the real one
                "case \"$*\" in *--with-new-pkgs*install*) echo 'E: --with-new-pkgs is not understood' >&2; exit 100;; esac\n"
                "op=; for a; do\n"
                "  case $a in dist-upgrade) [ \"$mode\" = odd ] && { echo what; exit 0; }; n=$(cat " +
                text +
                "/waiting 2>/dev/null || echo 0)\n"
                "    echo \"0 upgraded, 0 newly installed, 0 to remove and $n not upgraded.\"; exit 0;; esac\n"
                "  case $a in install|remove|update) op=$a; continue;; -*|*::*) continue;; esac\n"
                "  [ -z \"$op\" ] && continue\n"
                "  name=${a%%=*}; ver=${a#*=}; [ \"$ver\" = \"$a\" ] && ver=9.9-1\n"
                "  [ \"$mode\" = noop ] && continue\n"
                "  [ $op = install ] && [ -f " +
                text +
                "/gone.$ver ] && { echo \"E: Version '$ver' for '$name' was not found\" >&2; exit 100; }\n"
                "  if [ $op = install ]; then echo \"$ver\" > " +
                text +
                "/state.$name; echo \"Setting up $name ($ver)\"; fi\n"
                "  if [ $op = remove ]; then rm -f " +
                text +
                "/state.$name; echo \"Removing $name\"; fi\n"
                "done\n");
        tool("dpkg-query",
             "for a; do name=$a; done\n"
             "[ -f " +
                 text +
                 "/state.$name ] || { echo \"dpkg-query: no packages found matching $name\" >&2; exit 1; }\n"
                 "printf 'install ok installed|%s' \"$(cat " +
                 text + "/state.$name)\"\n");
        tool("dpkg", "expr \"$2\" \\< \"$4\" > /dev/null\n");
    }

    void tool(const std::string& name, const std::string& body) const
    {
        const std::string path = m_dir.filePath(name);

        base::Fs::writeFileAtomic(path, "#!/bin/sh\n" + body);
        std::filesystem::permissions(base::Fs::path(path), std::filesystem::perms::owner_all);
    }

    // apt-mark, with its holds in the file `held`. Without it this system has no holds.
    void withHolds() const
    {
        const std::string text = m_dir.path();

        set("held", "");
        tool("apt-mark",
             "echo \"mark $@\" >> " + text + "/log\ncd " + text +
                 "\n"
                 "[ \"$1\" = showhold ] && { cat held; exit 0; }\n"
                 "grep -vx \"$2\" held > held.new; [ \"$1\" = hold ] && echo \"$2\" >> held.new; mv held.new held\n");
    }

    std::string held() const { return base::Fs::readFile(m_dir.filePath("held"), 4096).value_or("none"); }

    void set(const std::string& file, const std::string& text) const
    {
        base::Fs::writeFileAtomic(m_dir.filePath(file), text);
    }

    std::string log() const { return base::Fs::readFile(m_dir.filePath("log"), 1 << 20).value_or(""); }

    std::vector<std::string> dirs() const { return { m_dir.path() }; }

    std::string path(const std::string& name) const { return m_dir.filePath(name); }

private:
    TempDir m_dir;
};

} // namespace updraft::test
