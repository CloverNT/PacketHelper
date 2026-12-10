#pragma once

#include <deque>
#include <filesystem>
#include <string>
#include <vector>

#include "Data/PacketRecord.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI::SessionIo {

bool exportToFile(const std::filesystem::path& path, const std::deque<PacketRecord>& records, std::string& error);
bool importFromFile(const std::filesystem::path& path, std::vector<PacketRecord>& out, std::string& error);

} // namespace PacketHelper::UI::SessionIo
