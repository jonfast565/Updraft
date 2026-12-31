# How the C++ code is written

`cppherd` (https://github.com/jonfast565/cppherd, `cppherd check`, `cppherd fix`) applies the rules marked *tool* to the whole repository; the others are for whoever writes or reviews code.
The test `conventions` runs `cppherd check` where cppherd is built, and says that it was skipped elsewhere.

How large things may be is in `.cppherd.json`, and `cppherd check` holds it (*tool*): 1000 lines for a class with its methods, 80 methods, and 4 `#if` lines about the system in a file. What is over that is in `overLimit` with its size and the reason. It may shrink and not grow:
who has to add to such a class makes a class of its own for that instead of raising the number.

## Files and classes
1. One class, struct or enum per file, and the file has its name (*tool*). A nested type stays in its class.
2. `Foo.cpp` has all methods of `Foo` (*tool*). Exceptions are in `.cppherd.json`, each with its reason.
3. A helper is a static member of the class that uses it, not a free function (*tool*). One stays free when it stands under an `#if`,
   a constant table uses it, or the class's header can't name its types.
4. `main.cpp` only starts a class that has the logic.
5. A file has at most 500 lines. A class that needs more does several jobs: give each its own class.
6. Every class has the same order: public, protected, private, and in each of them types, constants, constructors, destructor,
   functions, data. The order of the data stays as it is.
7. A header shows what a class does, the `.cpp` how (*tool*). Only a function of at most five lines has its body in the header, and
   templates.
8. A member has its default value where it is declared: `int m_count = 0;`.
9. As few `#if` as possible: what one system needs is inside one function, not around everybody who calls it.

## Top of a header
Every header begins with a box (*tool*): file, description, author, day of the last change. `cppherd fix` writes it. The description is
the first sentence of the comment above the class; where there is none, write one there, or into the box.

## Statements
10. Always braces, each on a line of its own (Allman), one statement per line, 120 columns, comments included (*tool*). A comment
   about a block is its first line, never behind the brace. No titles between dashes such as `// ---- the list ----`;
   `#pragma region` is fine, and the box on top of a header is the one exception. The `*` and `&` belong to the type: `int* p`.
   A struct has a line for each of its values, with Allman braces, and so has each row of a table and each member in the list of
   a constructor. An array of plain values stays on one line while it fits, with a space inside each brace: `{ 1, 2, 3 }`. A longer
   one has its braces on lines of their own and its values one step (4 spaces) further in, wherever it stands: in a call, a loop,
   a `return` or another list. C code follows all of this, too.
11. Empty lines separate steps, like paragraphs (*tool*): one before and one after every statement with braces, none at the start or
   end of a block, never two in a row. One comes after a lambda that something is set to (`h.onData = [reply](...)`), too. Variables that only this statement uses stand right above it, without an empty line between.
   Elsewhere the author decides, and uses them sparingly. So a comment can go right above a statement or its variable at any time,
   without another empty line, and still begins a paragraph.

   ```cpp
   const auto all = read();
   auto count = 0;

   for (const auto& one : all)
   {
       count += one.size();
   }

   // A comment fits in without another empty line.
   const auto limit = settings.limit();
   if (count > limit)
   {
       return refuse();
   }

   return accept(count);
   ```
   The body of a lambda is never on one line, unless it is empty: Allman braces, as everywhere.
   A lambda that is passed to a function has a name, in a variable above the statement (*tool*): `send(url, take)`. Where the tool only
   found `l1`, give it a better one when you work on that code.
12. Guard clauses first, at most two levels of nesting, functions of at most 40 lines, those
   with only a brace not counted.
13. A variable is declared where it is needed first, with its value.
14. No `else` after `return`, `break` or `continue` (*tool*).
15. No `?:` inside another `?:`: use guard clauses or a table.
16. One variable per declaration (*tool*).
17. A condition with four or more parts gets a name: `const bool isLate = ...`.
18. A lambda of more than 10 lines is a member function.
19. `std::ranges::sort(x)`, not `std::sort(x.begin(), x.end())` (*tool*), where every compiler that builds the file has it:
    `noRanges` in `.cppherd.json` lists the code that old compilers build, too.
20. A comment says why, not what the code says already.

## Names
21. A name says what it is. The further it is seen, the more it says: one letter only where every use is
    within about five lines.
22. What is true or false reads as a question: `isOpen`, `hasKey`, `canUndo`.
23. A fixed number has a name: `kMaxLogBytes`. Data in tests may stay as it is.

## New code only
24. At most four parameters; beyond that, a struct with named fields.
25. An enum instead of `true` or `false` where the call would not say what it means: `remove(Force::Yes)`. A setter says it:
    `setVisible(true)`.
26. A function returns its result instead of filling in a pointer such as `std::string *why`.

Not touched: `libs/legacy/cross/zlib` and `libs/legacy/cross/m68k`.
