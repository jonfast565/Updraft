// +--------------------------------------------------------------------------------------------------+
// | File:        Task.h                                                                              |
// | Description: A lazily started coroutine that owns its frame.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/TaskPromise.h"

#include <coroutine>
#include <functional>
#include <utility>

namespace updraft::io
{

// A lazily started coroutine that owns its frame. Awaiting it from another Task runs it and resumes the awaiter when
// it ends (its value, or its exception rethrown); a top-level Task is started with start() and stays owned by
// whoever holds it. Destroying a Task destroys its frame wherever it is suspended, and with it the awaiters it is
// suspended in (io::Sleep, io::Fetch), which cancel their timer or HTTP call: no callback resumes a frame that is gone.
// Never destroy a Task from inside its own body; a start() callback may destroy it.
template <typename T>
class [[nodiscard]] Task
{
public:
    using promise_type = detail::TaskPromise<T>;

    Task() = default;

    explicit Task(std::coroutine_handle<promise_type> h) noexcept
        : m_h(h)
    {}

    Task(Task&& o) noexcept
        : m_h(std::exchange(o.m_h, {}))
    {}

    Task& operator=(Task&& o) noexcept
    {
        if (this != &o)
        {
            reset();
            m_h = std::exchange(o.m_h, {});
        }

        return *this;
    }

    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;

    ~Task() { reset(); }

    bool valid() const noexcept { return bool(m_h); }

    bool done() const noexcept { return m_h && m_h.done(); }

    // Runs a top-level task up to its first suspension; `whenDone` runs once it has ended (result() is then ready).
    void start(std::function<void()> whenDone = {})
    {
        m_h.promise().whenDone = std::move(whenDone);
        m_h.resume();
    }

    // After done(): the value, or the exception the body ended with.
    T result() { return m_h.promise().take(); }

    void reset() noexcept
    {
        if (m_h)
        {
            std::exchange(m_h, {}).destroy();
        }
    }

    auto operator co_await() && noexcept
    {
        struct Awaiter
        {
            std::coroutine_handle<promise_type> h;

            bool await_ready() const noexcept { return !h || h.done(); }

            std::coroutine_handle<> await_suspend(std::coroutine_handle<> awaiting) noexcept
            {
                h.promise().continuation = awaiting;
                return h;
            }

            T await_resume() { return h.promise().take(); }
        };

        return Awaiter
        {
            m_h
        };
    }

private:
    std::coroutine_handle<promise_type> m_h;
};

} // namespace updraft::io

namespace updraft::io::detail
{

template <typename T>
Task<T> TaskPromise<T>::get_return_object() noexcept
{
    return Task<T>(std::coroutine_handle<TaskPromise<T>>::from_promise(*this));
}

inline Task<void> TaskPromise<void>::get_return_object() noexcept
{
    return Task<void>(std::coroutine_handle<TaskPromise<void>>::from_promise(*this));
}

} // namespace updraft::io::detail
