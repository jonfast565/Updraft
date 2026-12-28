// +--------------------------------------------------------------------------------------------------+
// | File:        TaskPromiseBase.h                                                                   |
// | Description: What every Task promise shares: who to resume when it ends, the exception it ended  |
// |              with, and for a top-level task the callback start() was given.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <coroutine>
#include <exception>
#include <functional>

namespace updraft::io::detail
{

// What every Task promise shares: who to resume when it ends, the exception it ended with, and for a top-level task
// the callback start() was given.
struct TaskPromiseBase
{
    std::coroutine_handle<> continuation;
    std::exception_ptr error;
    std::function<void()> whenDone;

    struct FinalAwaiter
    {
        bool await_ready() const noexcept { return false; }

        template <typename P>
        std::coroutine_handle<> await_suspend(std::coroutine_handle<P> h) noexcept
        {
            auto& promise = h.promise();

            if (promise.continuation)
            {
                return promise.continuation; // symmetric transfer back to the awaiting task
            }

            if (promise.whenDone)
            {
                auto done = std::move(promise.whenDone); // the callback may destroy the Task, and with it this frame

                done();
            }

            return std::noop_coroutine();
        }

        void await_resume() const noexcept {}
    };

    std::suspend_always initial_suspend() const noexcept { return {}; }

    FinalAwaiter final_suspend() const noexcept { return {}; }

    void unhandled_exception() noexcept { error = std::current_exception(); }
};

} // namespace updraft::io::detail
