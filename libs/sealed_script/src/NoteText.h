// +--------------------------------------------------------------------------------------------------+
// | File:        NoteText.h                                                                          |
// | Description: The stored word and the sentence for each note on how far a page of sealed output   |
// |              can be believed.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed_script/PageReader.h"

namespace updraft::sealed_script
{

struct NoteText
{
    using Note = PageReader::Note;

    Note note;
    const char* name;
    const char* text;
};

} // namespace updraft::sealed_script
