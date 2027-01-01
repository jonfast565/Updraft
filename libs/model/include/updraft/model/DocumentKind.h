// +--------------------------------------------------------------------------------------------------+
// | File:        DocumentKind.h                                                                      |
// | Description: What a signed document is.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

namespace updraft
{

// What a signed document is. It is part of what is signed, so one kind can never be offered as another.
enum class DocumentKind
{
    Trust,
    Root,
    Policy,
    Release,
    Command,
    Request,
    Machine,
    Proof,
    Vouch,
    Settings,
    Session,
    Output,
    Nearby,
    Package,
    Activation,
    Catalog,
    Grant,
    StepBack,
    Address,
    Files
};

} // namespace updraft
