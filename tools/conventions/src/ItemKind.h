#pragma once

namespace conventions {

// Loose: an alias, a constant, a macro call or a declaration.
enum class ItemKind { Type, Forward, Function, TestCase, Using, Loose, Directive, Comment };

} // namespace conventions
