#include "updraft/code_edit/ScriptLineData.h"

#include <QTextBlock>

namespace updraft::code_edit
{

using T = ScriptToken;

ScriptToken ScriptLineData::at(int column) const
{
    for (const ScriptSpan& s : spans)
    {
        if (column >= s.offset && column < s.offset + s.length)
        {
            return s.kind;
        }
    }

    return T::Plain;
}

} // namespace updraft::code_edit
