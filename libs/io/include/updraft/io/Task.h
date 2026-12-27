#pragma once
#include <coroutine>
#include <exception>
#include <functional>
#include <optional>
#include <utility>

namespace updraft::io
{

template <typename T = void>
class Task;

namespace detail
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
            auto& p = h.promise();

            if (p.continuation)
            {
                return p.continuation; // symmetric transfer back to the awaiting task
            }

            if (p.whenDone)
            {
                auto done = std::move(p.whenDone); // the callback may destroy the Task, and with it this frame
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

template <typename T>
struct TaskPromise : TaskPromiseBase
{
    std::optional<T> value;
    Task<T> get_return_object() noexcept;

    template <typename U>
    void return_value(U&& v)
    {
        value.emplace(std::forward<U>(v));
    }

    T take()
    {
        if (error)
        {
            std::rethrow_exception(error);
        }

        return std::move(*value);
    }
};

template <>
struct TaskPromise<void> : TaskPromiseBase
{
    Task<void> get_return_object() noexcept;

    void return_void() const noexcept {}

    void take() const
    {
        if (error)
        {
            std::rethrow_exception(error);
        }
    }
};

} // namespace detail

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

namespace detail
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

} // namespace detail

} // namespace updraft::io
