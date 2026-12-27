#include "Form.h"

#include "../support/QuickLook.h"

QStringList Form::fields()
{
    QStringList out;

    for (const auto& r : numbers()->rows())
    {
        out << r.value("key").toString();
    }

    return out;
}
