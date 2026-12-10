#pragma once

#include <filesystem>

#include "UI/UiBridge.hpp"

namespace PacketHelper::UI::AppPaths {

void                                       setPluginDir(std::filesystem::path dir);
[[nodiscard]] const std::filesystem::path& pluginDir();
[[nodiscard]] std::filesystem::path        settingsFile();
[[nodiscard]] std::filesystem::path        schemaDir();
[[nodiscard]] std::filesystem::path        fontsDir();

} // namespace PacketHelper::UI::AppPaths
