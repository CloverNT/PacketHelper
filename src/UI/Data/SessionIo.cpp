#include "Data/SessionIo.hpp"

#include <algorithm>

#include <CloverUIKit/Util/Json.hpp>
#include <CloverUIKit/Util/Utf.hpp>

namespace PacketHelper::UI::SessionIo {

bool exportToFile(const std::filesystem::path& path, const std::deque<PacketRecord>& records, std::string& error) {
    Util::JsonValue::Array arr;
    arr.reserve(records.size());
    for (const PacketRecord& rec: records) {
        Util::JsonValue::Object obj;
        obj.reserve(8);
        obj.emplace_back("captureId", static_cast<double>(rec.captureId));
        obj.emplace_back("ts", static_cast<double>(rec.tsUnixNanos));
        obj.emplace_back("kind", static_cast<int>(rec.kind));
        obj.emplace_back("seq", static_cast<double>(rec.seq));
        obj.emplace_back("enc", static_cast<int>(rec.enc));
        obj.emplace_back("command", rec.command);
        obj.emplace_back("uin", rec.uin);
        obj.emplace_back("body", Util::base64Encode(rec.body));
        arr.emplace_back(std::move(obj));
    }
    Util::JsonValue::Object root;
    root.emplace_back("version", 1);
    root.emplace_back("packets", std::move(arr));
    return Util::writeFileBytes(path, Util::dumpJson(Util::JsonValue(std::move(root)), true), &error);
}

bool importFromFile(const std::filesystem::path& path, std::vector<PacketRecord>& out, std::string& error) {
    std::string bytes;
    if (!Util::readFileBytes(path, bytes, &error)) {
        return false;
    }
    Util::JsonValue doc;
    if (!Util::parseJson(bytes, doc, &error)) {
        return false;
    }
    const auto& arr = doc.get("packets").asArray();
    out.clear();
    out.reserve(arr.size());
    for (const Util::JsonValue& v: arr) {
        if (!v.isObject()) {
            continue;
        }
        PacketRecord rec;
        rec.captureId   = static_cast<std::uint64_t>(v.get("captureId").asNumber());
        rec.tsUnixNanos = static_cast<std::int64_t>(v.get("ts").asNumber());
        rec.kind        = static_cast<PacketKind>(std::clamp(v.get("kind").asInt(), 0, 3));
        rec.seq         = static_cast<std::uint32_t>(v.get("seq").asNumber());
        rec.enc         = static_cast<EncryptionKind>(std::clamp(v.get("enc").asInt(), 0, 2));
        rec.command     = v.get("command").asString();
        rec.uin         = v.get("uin").asString();
        rec.body        = Util::base64Decode(v.get("body").asString());
        out.push_back(std::move(rec));
    }
    return true;
}

} // namespace PacketHelper::UI::SessionIo
