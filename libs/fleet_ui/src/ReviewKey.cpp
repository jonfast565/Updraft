#include "updraft/fleet_ui/ReviewKey.h"

#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/sealed_script/ScriptSealer.h"

namespace updraft::fleet_ui
{

using fleet::CommandReview;

// Keys from before a renewal open it too.
QString ReviewKey::read(CommandReview* review, const keys::KeyRef& key)
{
    if (!review->scriptUnread())
    {
        return {};
    }

    if (key.none())
    {
        return QStringLiteral("Choose your key to read what it does.");
    }

    std::string why;
    std::vector<std::string> mine;

    if (key.isSaved())
    {
        mine = keys::KeyRing::shared().openingKeys(&why);
    }
    else if (const auto one = keys::ApprovalKey::load(key); one.ok())
    {
        mine = { one.key };
    }
    else
    {
        why = one.error;
    }

    if (mine.empty())
    {
        return QString::fromStdString(why);
    }

    for (const std::string& secret : mine)
    {
        if (review->command().action == fleet::CommandAction::FileJob)
        {
            if (const auto job = sealed_script::ScriptSealer::openFileJob(review->command(), secret, &why))
            {
                review->setFileJob(*job);
                return {};
            }

            continue;
        }

        const auto script = sealed_script::ScriptSealer::open(review->command(), secret, &why);

        if (!script)
        {
            continue;
        }

        review->setScript(*script);
        return {};
    }

    return QStringLiteral("Your key can't open it: %1.").arg(QString::fromStdString(why));
}

} // namespace updraft::fleet_ui
