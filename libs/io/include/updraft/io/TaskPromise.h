// +--------------------------------------------------------------------------------------------------+
// | File:        TaskPromise.h                                                                       |
// | Description: The promise behind a coroutine task: holds its value or exception until it is       |
// |              taken.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/TaskPromiseBase.h"

#include <exception>
#include <optional>
#include <utility>

namespace updraft::io
{

template <typename T = void>
class Task;

} // namespace updraft::io

namespace updraft::io::detail
{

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

} // namespace updraft::io::detail
