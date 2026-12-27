#include "updraft/fleet_ui/CheckKinds.h"

namespace updraft::fleet_ui
{

namespace
{

struct Kind
{
    const char *id, *label, *hint;
};

constexpr Kind kKinds[] =
{
    {
        "exit-code",
        "Exit code is",
        "0"
    },
    {
        "output-contains",
        "Output contains",
        "ready"
    },
    {
        "file-exists",
        "File exists",
        "/usr/sbin/nginx"
    },
    {
        "program",
        "Program succeeds",
        "/bin/systemctl is-active nginx"
    }
};

}

QList<CheckKinds::Kind> CheckKinds::kinds()
{
    QList<Kind> out;

    for (const auto& k : kKinds)
    {
        out << Kind
        {
            QString::fromLatin1(k.id),
            QString::fromLatin1(k.label),
            QString::fromLatin1(k.hint)
        };
    }

    return out;
}

// Only a program is a command line; any other value is one word however many it has, and nobody has to quote it.
QString CheckKinds::written(const QString& kind, const QString& value)
{
    const bool plain = kind == u"program" || value.contains(u'"') || !value.contains(u' ');
    return plain ? value : u'"' + value + u'"';
}

QString CheckKinds::shown(const QString& kind, const QString& value)
{
    const bool quoted = kind != u"program" && value.size() > 2 && value.startsWith(u'"') && value.endsWith(u'"') &&
                        value.count(u'"') == 2;
    return quoted ? value.mid(1, value.size() - 2) : value;
}

} // namespace updraft::fleet_ui
