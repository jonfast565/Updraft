#include "Settings.h"

#include "llvm/Support/JSON.h"
#include "llvm/Support/MemoryBuffer.h"

#include <stdexcept>

namespace conventions {

Settings Settings::load(const std::filesystem::path &file)
{
    const auto buffer = llvm::MemoryBuffer::getFile(file.string());
    if (!buffer) {
        throw std::runtime_error("can't read " + file.string());
    }
    auto json = llvm::json::parse((*buffer)->getBuffer());
    if (!json || !json->getAsObject()) {
        llvm::consumeError(json.takeError());
        throw std::runtime_error(file.string() + " is no JSON object");
    }
    Settings settings;
    const std::pair<const char *, Table *> tables[] = {{"keepApart", &settings.keepApart},
                                                       {"sharedHelpers", &settings.sharedHelpers},
                                                       {"newNames", &settings.newNames},
                                                       {"stayFree", &settings.stayFree}};
    for (const auto &[name, table] : tables) {
        const llvm::json::Object *entries = json->getAsObject()->getObject(name);
        if (!entries) {
            throw std::runtime_error(file.string() + ": \"" + name + "\" is missing");
        }
        for (const auto &[key, value] : *entries) {
            (*table)[key.str()] = value.getAsString().value_or("").str();
        }
    }
    return settings;
}

} // namespace conventions
