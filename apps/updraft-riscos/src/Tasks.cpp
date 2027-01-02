#include "Tasks.h"

#include <kernel.h>
#include <swis.h>

namespace updraft::riscos
{

using legacy::Program;

std::optional<std::vector<Tasks::Task>> Tasks::all()
{
    struct Entry
    {
        int handle;
        const char* name; // ends with any control character
        int bytes;
        unsigned flags;
    };

    std::vector<Task> out;

    Entry block[16];
    for (int next = 0; next >= 0;)
    {
        const Entry* end = block;

        if (_swix(TaskManager_EnumerateTasks, _INR(0, 2) | _OUTR(0, 1), next, block, sizeof block, &next, &end))
        {
            return std::nullopt;
        }

        for (const Entry* e = block; e < end; ++e)
        {
            Task task =
            {
                e->handle,
                {},
                e->bytes,
                (e->flags & 1) != 0
            };

            for (const char* c = e->name; static_cast<unsigned char>(*c) >= ' '; ++c)
            {
                task.name += *c;
            }

            out.push_back(std::move(task));
        }
    }

    return out;
}

int Tasks::another(int own, const char* name)
{
    for (const Task& task : all().value_or(std::vector<Task>()))
    {
        if (task.name == name && task.handle != own)
        {
            return task.handle;
        }
    }

    return 0;
}

std::optional<std::vector<Program>> Tasks::list(const std::vector<std::string>&)
{
    const auto tasks = all();

    if (!tasks)
    {
        return std::nullopt;
    }

    std::vector<Program> out;

    for (const Task& task : *tasks)
    {
        if (task.module || task.name == kOwnName)
        {
            continue;
        }

        Program p;
        p.id = id(task);
        p.name = task.name;
        p.window = "Application";
        p.bytes = task.bytes;

        out.push_back(std::move(p));
    }

    return out;
}

std::string Tasks::end(const Program& program, bool)
{
    constexpr int kUserMessage = 17;
    constexpr int kQuit = 0;
    for (const Task& task : all().value_or(std::vector<Task>()))
    {
        if (id(task) != program.id)
        {
            continue;
        }

        int message[5] = { sizeof message, 0, 0, 0, kQuit };
        const _kernel_oserror* error = _swix(Wimp_SendMessage, _INR(0, 2), kUserMessage, message, task.handle);

        return error ? std::string("RISC OS could not ask it: ") + error->errmess : std::string();
    }

    return "It has quit already.";
}

} // namespace updraft::riscos
