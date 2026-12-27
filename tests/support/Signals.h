#pragma once
// Signals for std test helpers, and a spy that records them with QSignalSpy's reads: size(), first().at(0).toInt(),
// value<T>(), wait(ms). Emissions come on the suite's loop thread (TestLoop), so wait() pumps it.
#include "Test.h"

#include <any>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace updraft::test
{

template <class... A>
class Signal
{
public:
    using Slot = std::function<void(const A&...)>;

    int connect(Slot slot)
    {
        m_slots.emplace(++m_next, std::move(slot));
        return m_next;
    }

    void disconnect(int id) { m_slots.erase(id); }

    void operator()(const A&... args) const
    {
        const auto copy = m_slots; // a slot may disconnect itself
        for (const auto& [id, slot] : copy)
        {
            slot(args...);
        }
    }

private:
    std::map<int, Slot> m_slots;
    int m_next = 0;
};

class Spy
{
public:
    // One recorded argument, read the way a QVariant is.
    class Value
    {
    public:
        explicit Value(std::any v)
            : m_v(std::move(v))
        {}

        template <class T>
        T value() const
        {
            return std::any_cast<T>(m_v);
        }

        int toInt() const { return number<int>(); }

        std::int64_t toLongLong() const { return number<std::int64_t>(); }

        bool toBool() const { return std::any_cast<bool>(m_v); }

        std::string toString() const { return std::any_cast<std::string>(m_v); }

    private:
        template <class T>
        T number() const
        {
            if (const auto* i = std::any_cast<int>(&m_v))
            {
                return T(*i);
            }

            if (const auto* l = std::any_cast<std::int64_t>(&m_v))
            {
                return T(*l);
            }

            return T(std::any_cast<std::uint64_t>(m_v));
        }

        std::any m_v;
    };

    class Row
    {
    public:
        explicit Row(std::vector<Value> values)
            : m_values(std::move(values))
        {}

        const Value& at(std::size_t i) const { return m_values.at(i); }

        const Value& operator[](std::size_t i) const { return m_values.at(i); }

        std::size_t size() const { return m_values.size(); }

        const Value& first() const { return m_values.front(); }

        const Value& front() const { return m_values.front(); }

    private:
        std::vector<Value> m_values;
    };

    template <class O, class... A>
    Spy(O* object, Signal<A...> O::* signal)
    {
        auto* sig = &(object->*signal);
        const int id = sig->connect(
            [rows = m_rows](const A&... args)
            {
                rows->push_back(Row({ Value(std::any(args))... }));
            });
        m_disconnect = [sig, id]
        {
            sig->disconnect(id);
        };
    }

    ~Spy() { m_disconnect(); }

    Spy(const Spy&) = delete;
    Spy& operator=(const Spy&) = delete;

    std::int64_t size() const { return std::int64_t(m_rows->size()); }

    std::int64_t count() const { return size(); }

    bool isEmpty() const { return m_rows->empty(); }

    const Row& at(std::size_t i) const { return m_rows->at(i); }

    const Row& operator[](std::size_t i) const { return m_rows->at(i); }

    const Row& first() const { return m_rows->front(); }

    const Row& last() const { return m_rows->back(); }

    // The std names too, for call sites the type pass rewrote as list calls.
    bool empty() const { return isEmpty(); }

    const Row& front() const { return first(); }

    const Row& back() const { return last(); }

    Row takeFirst()
    {
        Row r = m_rows->front();
        m_rows->erase(m_rows->begin());
        return r;
    }

    void clear() { m_rows->clear(); }

    // Pumps the loop until the signal comes again (true) or the time is up (false), as QSignalSpy::wait does.
    bool wait(int timeoutMs = 5000)
    {
        const std::size_t before = m_rows->size();
        return Wait::waitFor(
            [&]
            {
                return m_rows->size() > before;
            },
            timeoutMs);
    }

private:
    std::shared_ptr<std::vector<Row>> m_rows = std::make_shared<std::vector<Row>>();
    std::function<void()> m_disconnect;
};

} // namespace updraft::test
