// +--------------------------------------------------------------------------------------------------+
// | File:        ListOps.h                                                                           |
// | Description: Appending and joining vectors the way QList does.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <type_traits>
#include <vector>

// Container operations the suites use that std spells differently: appending several items at once, a map lookup
// that gives a default instead of inserting, and a map's keys or values as a list.

namespace updraft::test
{

class ListOps
{
public:
    template <typename T>
    static std::vector<T>& append(std::vector<T>& list, std::type_identity_t<std::initializer_list<T>> items)
    {
        list.insert(list.end(), items);
        return list;
    }

    template <typename T>
    static std::vector<T> with(std::vector<T> list, std::type_identity_t<std::initializer_list<T>> items)
    {
        list.insert(list.end(), items);
        return list;
    }

    template <typename T>
    static std::vector<T> concat(std::vector<T> a, const std::vector<T>& b) // QList operator+
    {
        a.insert(a.end(), b.begin(), b.end());
        return a;
    }

    template <class T>
    static std::vector<T>& appendAll(std::vector<T>& list, const std::vector<T>& more)
    {
        list.insert(list.end(), more.begin(), more.end());
        return list;
    }

    template <typename T, typename U>
    static bool contains(const std::vector<T>& list, const U& v)
    {
        for (const T& x : list)
        {
            if (x == v)
            {
                return true;
            }
        }

        return false;
    }

    template <typename T, typename U>
    static std::ptrdiff_t indexOf(const std::vector<T>& list, const U& v)
    {
        for (std::size_t i = 0; i < list.size(); ++i)
        {
            if (list[i] == v)
            {
                return std::ptrdiff_t(i);
            }
        }

        return -1;
    }

    template <typename T>
    static std::vector<T> mid(const std::vector<T>& list, std::ptrdiff_t pos, std::ptrdiff_t n = -1)
    {
        if (pos < 0 || std::size_t(pos) >= list.size())
        {
            return {};
        }

        const std::size_t end = n < 0 ? list.size() : std::min(list.size(), std::size_t(pos + n));

        return std::vector<T>(list.begin() + pos, list.begin() + std::ptrdiff_t(end));
    }

    template <typename T, typename U>
    static std::ptrdiff_t removeAll(std::vector<T>& list, const U& v)
    {
        const auto before = list.size();

        std::erase(list, v);
        return std::ptrdiff_t(before - list.size());
    }

    template <typename T>
    static T takeFirst(std::vector<T>& list)
    {
        T moved = std::move(list.front());

        list.erase(list.begin());
        return moved;
    }

    template <typename T>
    static T takeLast(std::vector<T>& list)
    {
        T moved = std::move(list.back());

        list.pop_back();
        return moved;
    }

    template <typename T>
    static T value(const std::vector<T>& list, std::ptrdiff_t i, const T& def = T())
    {
        return i >= 0 && std::size_t(i) < list.size() ? list[std::size_t(i)] : def;
    }
};

} // namespace updraft::test
