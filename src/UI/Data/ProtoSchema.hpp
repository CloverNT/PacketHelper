#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "UI/UiBridge.hpp"

namespace PacketHelper::UI::Proto {

enum class ScalarKind : std::uint8_t {
    None = 0,
    Int32,
    Int64,
    Uint32,
    Uint64,
    Sint32,
    Sint64,
    Bool,
    Fixed32,
    Sfixed32,
    Float,
    Fixed64,
    Sfixed64,
    Double,
    String,
    Bytes,
};

struct EnumDef {
    std::string                         fullName;
    std::string                         shortName;
    std::map<std::int64_t, std::string> values;
};

struct FieldDef {
    std::uint32_t number{};
    std::string   name;
    std::string   rawType;
    ScalarKind    scalar{ScalarKind::None};
    std::string   resolvedType;
    bool          isEnum{false};
    bool          isMessage{false};
    bool          repeated{false};
};

struct MessageDef {
    std::string                                 fullName;
    std::string                                 shortName;
    std::unordered_map<std::uint32_t, FieldDef> fields;
};

class SchemaSet {
public:
    void clear();

    bool addProtoText(std::string_view source, std::string* err = nullptr);
    void link();

    [[nodiscard]] const MessageDef* findMessage(std::string_view name) const;
    [[nodiscard]] const EnumDef*    findEnum(std::string_view name) const;

    [[nodiscard]] std::size_t messageCount() const noexcept {
        return mUserMessageCount;
    }
    [[nodiscard]] std::vector<std::string> messageNames() const;

    [[nodiscard]] static std::vector<std::string> extractImports(std::string_view source);

private:
    [[nodiscard]] const std::string*
    resolveTypeName(std::string_view scope, std::string_view raw, bool& outIsEnum) const;

    std::unordered_map<std::string, MessageDef>  mMessages;
    std::unordered_map<std::string, EnumDef>     mEnums;
    std::unordered_map<std::string, std::string> mShortToFullMsg;
    std::unordered_map<std::string, std::string> mShortToFullEnum;
    std::size_t                                  mUserMessageCount{};
};

} // namespace PacketHelper::UI::Proto
