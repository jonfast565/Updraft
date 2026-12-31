// +--------------------------------------------------------------------------------------------------+
// | File:        ChangeType.h                                                                        |
// | Description: The enum ChangeType                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::publish
{

enum class ChangeType
{
    Text,
    Line,   // a text of 500 bytes at most
    Signed, // a document or its signatures
    Number,
    Flag,
    Object,
    List // of texts
};

} // namespace updraft::publish
