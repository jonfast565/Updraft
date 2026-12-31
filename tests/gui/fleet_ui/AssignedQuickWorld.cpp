#include "AssignedQuickWorld.h"

#include "updraft/fleet_forms/FleetSorting.h"

using namespace updraft;
using namespace updraft::fleet_ui;

void AssignedQuickWorld::asksFor(int i, const char* package, const char* note) const
{
    report(base::Json()
               .set("type", "software_request")
               .set("machine", id(i).toStdString())
               .set("package", package)
               .set("note", note)
               .dump());
}

void AssignedQuickWorld::begin(const QString& who)
{
    go(who);
    offer("notes", { { "name", "Notes" } });
    offer("atlas", { { "name", "Atlas" } });
    software()->setView(SoftwareDesk::Assigned);
    UPDRAFT_TRY_COMPARE(assigned()->state(), int(AssignDesk::Empty), 10000);
    UPDRAFT_TRY(core.sorting()->known(), 10000);
}

void AssignedQuickWorld::assignTo(const QStringList& keys, bool standing) const
{
    assigned()->create("atlas");
    form()->setKind(AssignForm::Chosen);

    for (const QString& k : keys)
    {
        form()->include()->toggle(k);
    }

    form()->setStanding(standing);
    UPDRAFT_TRY_MESSAGE(form()->whyNot().isEmpty(), qPrintable(form()->whyNot()), 10000);
    form()->save();
    UPDRAFT_TRY_COMPARE(assigned()->list()->count(), 1, 10000);
}
