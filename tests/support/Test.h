// +--------------------------------------------------------------------------------------------------+
// | File:        Test.h                                                                              |
// | Description: The assertions of every suite, named after QtTest's and built on doctest.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Compare.h"
#include "Rows.h"
#include "Skip.h"
#include "Suite.h"
#include "Wait.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

// The std test harness: doctest, plus what the suites used from QtTest. A suite is a class whose public member
// functions are its cases (UPDRAFT_CASE / UPDRAFT_DATA_CASE register them in declaration order); like QtTest, one
// object serves the whole suite, initTestCase() runs before its first case and cleanupTestCase() at exit, init() and
// cleanup() around every case (cleanup() also after a failure), and a `<case>_data()` function adds rows, each run as a
// subcase.

// QtTest's assertions. Like QVERIFY and QCOMPARE they end the case on failure.
// One full expression, as in QCOMPARE: values that refer into temporaries are compared before the temporaries die.
#define UPDRAFT_COMPARE(actual, expected)                                                                             \
    do {                                                                                                               \
        const ::updraft::test::Compare::Outcome updraft_outcome_ =                                                     \
            ::updraft::test::Compare::check((actual), (expected), #actual, #expected);                                 \
        DOCTEST_REQUIRE_MESSAGE(updraft_outcome_.ok, updraft_outcome_.text);                                          \
    } while (0)

#define UPDRAFT_SKIP(why)                                                                                              \
    do {                                                                                                               \
        ::updraft::test::Skip::mark(why);                                                                              \
        return;                                                                                                        \
    } while (0)

#define UPDRAFT_TRY(cond, ms) DOCTEST_REQUIRE_MESSAGE(::updraft::test::Wait::waitFor([&] { return bool(cond); }, (ms)), #cond)
#define UPDRAFT_TRY_MESSAGE(cond, message, ms) \
    DOCTEST_REQUIRE_MESSAGE(::updraft::test::Wait::waitFor([&] { return bool(cond); }, (ms)), message)

#define UPDRAFT_TRY_COMPARE(actual, expected, ms)                                                                      \
    do {                                                                                                               \
        ::updraft::test::Wait::waitFor([&] { return ::updraft::test::Compare::equal((actual), (expected)); }, (ms));     \
        UPDRAFT_COMPARE(actual, expected);                                                                             \
    } while (0)

#define UPDRAFT_FETCH(Type, name) Type name = ::updraft::test::Rows::fetch<Type>(#name)
// Registration, in the order the suite declares its cases.
#define UPDRAFT_CASE(Cls, fn) \
    DOCTEST_TEST_CASE(#Cls "::" #fn) { ::updraft::test::Suite<Cls>::run(#fn, &Cls::fn); }

#define UPDRAFT_DATA_CASE(Cls, fn) \
    DOCTEST_TEST_CASE(#Cls "::" #fn) { ::updraft::test::Suite<Cls>::runData(#fn, &Cls::fn##_data, &Cls::fn); }
