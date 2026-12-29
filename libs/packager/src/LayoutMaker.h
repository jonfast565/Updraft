// +--------------------------------------------------------------------------------------------------+
// | File:        LayoutMaker.h                                                                       |
// | Description: What a recipe for an installer without Updraft asks for, as the writers of          |
// |              installers want to have it.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Layout.h"
#include "updraft/packager/Finding.h"
#include "updraft/packager/Recipe.h"

#include <functional>
#include <string>

namespace updraft::packager
{

// What a recipe for an installer without Updraft asks for, as the writers of installers want to have it.
class LayoutMaker
{
public:
    // "" or why not.
    static std::string make(const Finding& found, const Recipe& recipe, const std::function<bool()>& cancelled,
                            installers::Layout* layout);

    static std::string folderOf(const Finding& found, const Recipe& recipe);

private:
    static std::string iconOf(const Finding& found, const std::string& program);
};

} // namespace updraft::packager
