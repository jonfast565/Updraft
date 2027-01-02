#include "ScreenProgram.h"

#include "../src/PairedLine.h"
#include "../src/ScreenHelper.h"
#include "MacScreen.h"
#include "updraft/legacy/FarScreen.h"
#include "updraft/legacy/ScreenServer.h"

#import <Cocoa/Cocoa.h>

#include <cstdlib>
#include <grp.h>
#include <pwd.h>
#include <sys/mman.h>
#include <unistd.h>

namespace updraft::macosx
{

bool ScreenProgram::becomes(int user)
{
    if (user <= 0)
    {
        return false;
    }

    if (geteuid() != 0)
    {
        return int(geteuid()) == user;
    }

    const passwd* person = getpwuid(uid_t(user));

    if (!person || initgroups(person->pw_name, int(person->pw_gid)) != 0 || setgid(person->pw_gid) != 0 ||
        setuid(person->pw_uid) != 0)
    {
        return false;
    }

    setenv("HOME", person->pw_dir, 1);
    setenv("USER", person->pw_name, 1);
    return setuid(0) != 0;
}

int ScreenProgram::run(int count, char** words)
{
    if (count != 2 || !becomes(std::atoi(words[1])))
    {
        return 1;
    }

    constexpr std::size_t kSize = legacy::FarScreen::kMemory;
    void* memory = mmap(nullptr, kSize, PROT_READ | PROT_WRITE, MAP_SHARED, ScreenHelper::kMemory, 0);

    if (memory == MAP_FAILED)
    {
        return 1;
    }

    NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];

    [NSApplication sharedApplication];
    [NSApp finishLaunching];

    {
        PairedLine line(ScreenHelper::kLine, 0);
        MacScreen screen;

        legacy::ScreenServer(line, screen, static_cast<std::uint8_t*>(memory), kSize).run();
    }

    [pool release];
    return 0;
}

} // namespace updraft::macosx
