#include "Posts.h"

#include <mutex>
#include <vector>

void Posts::run()
{
    std::vector<Callback> now;

    {
        const std::lock_guard hold(lock);

        now.swap(waiting);
    }

    for (const Callback& cb : now)
    {
        cb();
    }
}
