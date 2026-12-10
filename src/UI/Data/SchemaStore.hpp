#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Data/ProtoSchema.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

struct CmdEntry {
    std::string req;
    std::string resp;
    bool        oidb{false};
};

class SchemaStore {
public:
    static SchemaStore& instance();

    void ensureBundled();
    void reloadBundled();
    void clearAll();

    std::size_t importFolder(const std::filesystem::path& folder, std::string* err = nullptr);
    std::size_t importFiles(const std::vector<std::filesystem::path>& files, std::string* err = nullptr);
    std::size_t importCmdMap(const std::filesystem::path& jsonPath, std::string* err = nullptr);

    [[nodiscard]] const Proto::SchemaSet& schemas() const noexcept {
        return mSchemas;
    }
    [[nodiscard]] const CmdEntry*          findCmd(std::string_view command) const;
    [[nodiscard]] std::vector<std::string> messageNames() const {
        return mSchemas.messageNames();
    }
    [[nodiscard]] std::vector<std::string> knownCommands() const;
    [[nodiscard]] std::string              statusText() const;

    std::uint64_t addChangeListener(std::function<void()> cb);
    void          removeChangeListener(std::uint64_t id);

private:
    std::size_t loadProtoFilesWithImports(const std::vector<std::filesystem::path>& files,
                                          const std::filesystem::path&              searchRoot,
                                          std::string*                              err);
    void        rebuildOidbFallbacks();
    void        notifyChanged();

    Proto::SchemaSet                                             mSchemas;
    std::unordered_map<std::string, CmdEntry>                    mCmdMap;
    std::unordered_map<std::string, CmdEntry>                    mOidbHexFallback;
    bool                                                         mBundledChecked{false};
    std::uint64_t                                                mNextListenerId{1};
    std::vector<std::pair<std::uint64_t, std::function<void()>>> mListeners;
};

} // namespace PacketHelper::UI
