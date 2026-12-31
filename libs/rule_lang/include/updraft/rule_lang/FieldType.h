// +--------------------------------------------------------------------------------------------------+
// | File:        FieldType.h                                                                         |
// | Description: The one definition of what a rule may talk about.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"

namespace updraft::fleet
{

// The one definition of what a rule may talk about. The parser checks against it, the highlighter and completion read
// it, and docs/rule-language.md is generated from it (a test fails when they differ), so they cannot drift apart.
// Package is an OS package's version, written in quotes and ordered as the machine's package manager orders it.
// Choice is text with a fixed set of answers (FieldDef::choices), so a misspelt one is an error, not a rule that never
// matches.
enum class FieldType
{
    Text,
    Number,
    Bool,
    Version,
    Size,
    Duration,
    Choice,
    Package
};

} // namespace updraft::fleet
