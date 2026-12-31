#include "MessageOption.h"

using namespace updraft;

void MessageOption::add(base::CommandLine* p)
{
    p->add({ "title", "text", "push message: its title (at most 80 characters)", "" })
        .add({ "text", "text", "push message: what it says (at most 500 characters)", "" })
        .add({ "urgent", "", "push message: a window that stays until somebody closes it", "" });
}

bool MessageOption::read(const base::CommandLine& p, fleet::UserMessage* out, std::string* why)
{
    *out = { p.value("title"), p.value("text"), p.isSet("urgent") };
    *why = fleet::UserMessage::titleProblem(out->title);

    if (!why->empty())
    {
        *why = "--title: " + *why;

        return false;
    }

    *why = fleet::UserMessage::textProblem(out->text);

    if (!why->empty())
    {
        *why = "--text: " + *why;
    }

    return why->empty();
}
