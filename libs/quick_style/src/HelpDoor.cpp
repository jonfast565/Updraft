#include "updraft/quick_style/HelpDoor.h"

namespace updraft::quick_style
{

void HelpDoor::open(const QString& where)
{
    if (there())
    {
        opener()(where);
    }
}

HelpDoor::Opener& HelpDoor::opener()
{
    static Opener opener;

    return opener;
}

} // namespace updraft::quick_style
