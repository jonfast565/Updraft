# How the C++ code is written

`tools/conventions` applies the rules marked *tool* to the whole repository; the others are for whoever writes or reviews code.

## Files and classes
1. One class, struct or enum per file, and the file has its name (*tool*). A nested type stays in its class.
2. `Foo.cpp` has all methods of `Foo` (*tool*). Exceptions are in `tools/conventions/conventions.json`, each with its reason.
3. A helper is a static member of the class that uses it, not a free function (*tool*).
4. `main.cpp` only starts a class that has the logic.
5. A file has at most 500 lines. A class that needs more does several jobs: give each its own class.
6. Every class has the same order: public, protected, private, and its data last (*tool*, where the order of the data doesn't change).

## Statements
7. Always braces, one statement per line, 120 columns, comments included (*tool*). No banners such as `// -----`.
8. Empty lines separate steps, like paragraphs (*tool*): one before and one after every statement with braces, none at the start or
   end of a block, never two in a row. Variables that only this statement uses stand right above it, without an empty line between.
   Elsewhere the author decides, and uses them sparingly. So a comment can go right above a statement or its variable at any time,
   without another empty line, and still begins a paragraph.

   ```cpp
   const auto all = read();
   auto count = 0;

   for (const auto &one : all) {
       count += one.size();
   }

   // A comment fits in without another empty line.
   const auto limit = settings.limit();
   if (count > limit) {
       return refuse();
   }

   return accept(count);
   ```
9. Guard clauses first, at most two levels of nesting, functions of at most 40 lines.
10. No `else` after `return`, `break` or `continue` (*tool*).
11. No `?:` inside another `?:`: use guard clauses or a table.
12. One variable per declaration (*tool*).
13. A condition with four or more parts gets a name: `const bool isLate = ...`.
14. A lambda of more than 10 lines is a member function.
15. `std::ranges::sort(x)`, not `std::sort(x.begin(), x.end())` (*tool*), where every compiler that builds the file has it.

## Names
16. A name says what it is. One letter is only for a loop's counter and in a lambda of one line.
17. What is true or false reads as a question: `isOpen`, `hasKey`, `canUndo`.
18. A fixed number has a name: `kMaxLogBytes`. Data in tests may stay as it is.

## New code only
19. At most four parameters; beyond that, a struct with named fields.
20. An enum instead of `true` or `false` where the call would not say what it means: `remove(Force::Yes)`.

Not touched: `libs/legacy/cross/zlib`, `libs/legacy/cross/m68k`, `tests/parity/uds/reference`.
