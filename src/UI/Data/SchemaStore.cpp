#include "Data/SchemaStore.hpp"

#include <algorithm>
#include <cstdio>
#include <unordered_set>

#include <CloverUIKit/Util/Json.hpp>
#include <CloverUIKit/Util/Utf.hpp>

#include "App/AppPaths.hpp"
#include "Data/OutputLog.hpp"

namespace PacketHelper::UI {

SchemaStore& SchemaStore::instance() {
    static SchemaStore s;
    return s;
}

void SchemaStore::ensureBundled() {
    if (mBundledChecked) {
        return;
    }
    mBundledChecked = true;
    reloadBundled();
}

void SchemaStore::reloadBundled() {
    mSchemas.clear();
    mCmdMap.clear();
    mOidbHexFallback.clear();

    const std::filesystem::path root = AppPaths::schemaDir();
    std::error_code             ec;
    if (!std::filesystem::exists(root, ec)) {
        notifyChanged();
        return;
    }

    const std::filesystem::path protoDir = root / "proto";
    if (std::filesystem::is_directory(protoDir, ec)) {
        importFolder(protoDir, nullptr);
    } else {
        importFolder(root, nullptr);
    }

    const std::filesystem::path mapFile = root / "qq_cmd_map.json";
    if (std::filesystem::is_regular_file(mapFile, ec)) {
        importCmdMap(mapFile, nullptr);
    }

    if (mSchemas.messageCount() > 0 || !mCmdMap.empty()) {
        logProtocol("已加载协议定义：" + statusText());
    }
    notifyChanged();
}

void SchemaStore::clearAll() {
    mSchemas.clear();
    mCmdMap.clear();
    mOidbHexFallback.clear();
    logProtocol("已清空协议定义与命令映射");
    notifyChanged();
}

std::size_t SchemaStore::loadProtoFilesWithImports(const std::vector<std::filesystem::path>& files,
                                                   const std::filesystem::path&              searchRoot,
                                                   std::string* const                        err) {
    std::unordered_set<std::string>    visited;
    std::vector<std::filesystem::path> queue       = files;
    std::size_t                        loadedFiles = 0;

    while (!queue.empty()) {
        std::filesystem::path cur = std::move(queue.back());
        queue.pop_back();

        std::error_code   ec;
        const auto        canon = std::filesystem::weakly_canonical(cur, ec);
        const std::string key   = Util::pathToUtf8(ec ? cur : canon);
        if (visited.contains(key)) {
            continue;
        }
        visited.insert(key);

        std::string content;
        if (!Util::readFileBytes(cur, content, err)) {
            continue;
        }
        if (mSchemas.addProtoText(content, err)) {
            ++loadedFiles;
        }

        for (const std::string& imp: Proto::SchemaSet::extractImports(content)) {
            const auto            rel   = Util::pathFromUtf8(imp);
            std::filesystem::path cand1 = searchRoot / rel;
            std::filesystem::path cand2 = cur.parent_path() / rel;
            if (!searchRoot.empty() && std::filesystem::is_regular_file(cand1, ec)) {
                queue.push_back(std::move(cand1));
            } else if (std::filesystem::is_regular_file(cand2, ec)) {
                queue.push_back(std::move(cand2));
            }
        }
    }

    mSchemas.link();
    return loadedFiles;
}

std::size_t SchemaStore::importFolder(const std::filesystem::path& folder, std::string* const err) {
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) {
        if (err) {
            *err = "目录不存在";
        }
        return 0;
    }

    std::vector<std::filesystem::path> files;
    for (std::filesystem::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec) && Util::equalsInsensitive(Util::pathToUtf8(it->path().extension()), ".proto")) {
            files.push_back(it->path());
        }
    }

    const std::size_t n = loadProtoFilesWithImports(files, folder, err);
    notifyChanged();
    return n;
}

std::size_t SchemaStore::importFiles(const std::vector<std::filesystem::path>& files, std::string* const err) {
    if (files.empty()) {
        return 0;
    }
    const std::filesystem::path root = files.front().parent_path();
    const std::size_t           n    = loadProtoFilesWithImports(files, root, err);
    notifyChanged();
    return n;
}

std::size_t SchemaStore::importCmdMap(const std::filesystem::path& jsonPath, std::string* const err) {
    std::string raw;
    if (!Util::readFileBytes(jsonPath, raw, err)) {
        return 0;
    }
    Util::JsonValue root;
    if (!Util::parseJson(raw, root, err) || !root.isObject()) {
        if (err && err->empty()) {
            *err = "命令映射 JSON 顶层必须是对象";
        }
        return 0;
    }

    std::size_t count = 0;
    for (const auto& [cmd, val]: root.asObject()) {
        if (cmd.empty() || !val.isObject()) {
            continue;
        }
        CmdEntry entry;
        entry.req    = val.get("req").asString();
        entry.resp   = val.get("resp").asString();
        entry.oidb   = val.get("oidb").asBool(false);
        mCmdMap[cmd] = std::move(entry);
        ++count;
    }
    rebuildOidbFallbacks();
    notifyChanged();
    return count;
}

namespace {

    bool parseOidbCommandParts(std::string_view cmd, std::string& outHexLower, std::string& outSvc) {
        outHexLower.clear();
        outSvc.clear();
        constexpr std::string_view kPfx1 = "OidbSvcTrpcTcp.";
        constexpr std::string_view kPfx2 = "OidbSvc.";
        if (cmd.size() > kPfx1.size() && Util::equalsInsensitive(cmd.substr(0, kPfx1.size()), kPfx1)) {
            cmd.remove_prefix(kPfx1.size());
        } else if (cmd.size() > kPfx2.size() && Util::equalsInsensitive(cmd.substr(0, kPfx2.size()), kPfx2)) {
            cmd.remove_prefix(kPfx2.size());
        } else {
            return false;
        }
        if (cmd.size() < 3 || cmd[0] != '0' || (cmd[1] != 'x' && cmd[1] != 'X')) {
            return false;
        }
        const std::size_t      under   = cmd.find('_');
        const std::string_view hexPart = (under == std::string_view::npos) ? cmd : cmd.substr(0, under);
        if (hexPart.size() < 3) {
            return false;
        }
        outHexLower.reserve(hexPart.size());
        outHexLower.push_back('0');
        outHexLower.push_back('x');
        for (std::size_t i = 2; i < hexPart.size(); ++i) {
            const char ch = hexPart[i];
            if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F'))) {
                return false;
            }
            outHexLower.push_back((ch >= 'A' && ch <= 'F') ? static_cast<char>(ch - 'A' + 'a') : ch);
        }
        if (under != std::string_view::npos && under + 1 < cmd.size()) {
            outSvc.assign(cmd.substr(under + 1));
        }
        return true;
    }

} // namespace

void SchemaStore::rebuildOidbFallbacks() {
    mOidbHexFallback.clear();
    std::unordered_set<std::string> ambiguous;
    for (const auto& [cmd, entry]: mCmdMap) {
        if (!entry.oidb) {
            continue;
        }
        std::string hexLower;
        std::string svc;
        if (!parseOidbCommandParts(cmd, hexLower, svc)) {
            continue;
        }
        if (ambiguous.contains(hexLower)) {
            continue;
        }
        const auto it = mOidbHexFallback.find(hexLower);
        if (it == mOidbHexFallback.end()) {
            mOidbHexFallback.emplace(hexLower, entry);
        } else if (it->second.req != entry.req || it->second.resp != entry.resp) {
            ambiguous.insert(hexLower);
            it->second.req.clear();
            it->second.resp.clear();
            it->second.oidb = true;
        }
    }
}

const CmdEntry* SchemaStore::findCmd(const std::string_view command) const {
    if (const auto it = mCmdMap.find(std::string(command)); it != mCmdMap.end()) {
        return &it->second;
    }
    std::string hexLower;
    std::string svc;
    if (parseOidbCommandParts(command, hexLower, svc)) {
        const std::string normKey = "OidbSvcTrpcTcp." + hexLower + "_" + (svc.empty() ? "0" : svc);
        if (const auto it = mCmdMap.find(normKey); it != mCmdMap.end()) {
            return &it->second;
        }
        if (const auto fit = mOidbHexFallback.find(hexLower); fit != mOidbHexFallback.end()) {
            return &fit->second;
        }
        static const CmdEntry kGenericOidb{.req = {}, .resp = {}, .oidb = true};
        return &kGenericOidb;
    }
    return nullptr;
}

std::vector<std::string> SchemaStore::knownCommands() const {
    std::vector<std::string> cmds;
    cmds.reserve(mCmdMap.size());
    for (const auto& [k, _]: mCmdMap) {
        cmds.push_back(k);
    }
    std::ranges::sort(cmds);
    return cmds;
}

std::string SchemaStore::statusText() const {
    if (mSchemas.messageCount() == 0 && mCmdMap.empty()) {
        return "未加载 Proto";
    }
    char buf[128]{};
    std::snprintf(buf, sizeof(buf), "%zu 消息 · %zu 映射", mSchemas.messageCount(), mCmdMap.size());
    return buf;
}

std::uint64_t SchemaStore::addChangeListener(std::function<void()> cb) {
    if (!cb)
        return 0;
    const std::uint64_t id = mNextListenerId++;
    mListeners.emplace_back(id, std::move(cb));
    return id;
}

void SchemaStore::removeChangeListener(const std::uint64_t id) {
    std::erase_if(mListeners, [id](const auto& kv) { return kv.first == id; });
}

void SchemaStore::notifyChanged() {
    auto copy = mListeners;
    for (const auto& [_, cb]: copy) {
        if (cb)
            cb();
    }
}

} // namespace PacketHelper::UI
