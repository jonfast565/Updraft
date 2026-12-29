#include "LayoutMaker.h"

#include "FileList.h"

#include "updraft/base/Text.h"
#include "updraft/packager/AppPicture.h"

#include <algorithm>

namespace updraft::packager
{

using installers::Layout;

std::string LayoutMaker::make(const Finding& found, const Recipe& recipe, const std::function<bool()>& cancelled,
                              Layout* layout)
{
    layout->id = recipe.product;
    layout->name = recipe.name;
    layout->version = recipe.version;
    layout->publisher = base::Text::trimmed(recipe.publisher);
    layout->platform = recipe.platform;
    layout->signWith = recipe.signWith;

    if (found.in(Finding::Kind::MacApp))
    {
        layout->bundle = found.path;
        layout->folder = "/Applications";
        layout->everyMac = std::ranges::count(found.platforms, "macos-x64") > 0;
        return {};
    }

    FileList list(cancelled);

    if (std::string why = list.read(found); !why.empty())
    {
        return why;
    }

    if (list.files().empty())
    {
        return "it holds no files";
    }

    // Files say nothing about the kind of Mac; a program does
    layout->everyMac = !found.in(Finding::Kind::Program) || std::ranges::count(found.platforms, "macos-x64") > 0;
    layout->folder = folderOf(found, recipe);
    layout->files = list.files();

    const std::string where = recipe.offered(found);

    if (where.empty())
    {
        return {};
    }

    const bool isFolder = found.in(Finding::Kind::Folder);

    layout->offer = where == "PATH" ? Layout::Offer::Terminal : Layout::Offer::Menu;
    layout->starts = isFolder ? recipe.opens : list.files().front().path;

    const auto isStarted = [layout](const installers::PackedFile& f)
    {
        return f.path == layout->starts && f.kind == installers::PackedFile::Kind::File;
    };

    if (std::ranges::none_of(layout->files, isStarted))
    {
        return "it holds no file " + layout->starts;
    }

    layout->icon = iconOf(found, isFolder ? found.path + "/" + recipe.opens : found.path);
    return {};
}

std::string LayoutMaker::folderOf(const Finding& found, const Recipe& recipe)
{
    std::string folder = recipe.folder.empty() ? recipe.usualFolder(found) : recipe.folder;

    while (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\'))
    {
        folder.pop_back();
    }

    return folder;
}

std::string LayoutMaker::iconOf(const Finding& found, const std::string& program)
{
    constexpr int kSide = 256;
    const auto picture = found.picture ? found.picture : AppPicture::of(program);

    return picture ? picture->square(kSide).toPng() : std::string();
}

} // namespace updraft::packager
