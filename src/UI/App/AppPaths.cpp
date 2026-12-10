#include "App/AppPaths.hpp"

#include <utility>

namespace PacketHelper::UI::AppPaths {
namespace {
    std::filesystem::path gDir;
}

void setPluginDir(std::filesystem::path dir) {
    gDir = std::move(dir);
}

const std::filesystem::path& pluginDir() {
    return gDir;
}

std::filesystem::path settingsFile() {
    return gDir.empty() ? std::filesystem::path{} : (gDir / "PacketHelper.ini");
}

std::filesystem::path schemaDir() {
    return gDir.empty() ? std::filesystem::path{} : (gDir / "schema");
}

std::filesystem::path fontsDir() {
    return gDir.empty() ? std::filesystem::path{} : (gDir / "fonts");
}

} // namespace PacketHelper::UI::AppPaths
