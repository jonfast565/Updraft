// +--------------------------------------------------------------------------------------------------+
// | File:        Result.h                                                                            |
// | Description: Minimal expected<T, Error> (C++20 has no std::expected).                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/base/Time.h"

#include <variant>

namespace updraft::base
{

// Minimal expected<T, Error> (C++20 has no std::expected).
template <typename T>
class Result
{
public:
    Result(T value)
        : m_v(std::move(value))
    {}

    Result(Error error)
        : m_v(std::move(error))
    {}

    bool ok() const { return std::holds_alternative<T>(m_v); }

    explicit operator bool() const { return ok(); }

    T& value() { return std::get<T>(m_v); }

    const T& value() const { return std::get<T>(m_v); }

    T* operator->() { return &value(); }

    const T* operator->() const { return &value(); }

    T& operator*() { return value(); }

    const T& operator*() const { return value(); }

    const Error& error() const { return std::get<Error>(m_v); }

private:
    std::variant<T, Error> m_v;
};

} // namespace updraft::base
