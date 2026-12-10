#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Data/ProtoSchema.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI::pb {

enum class Kind : std::uint8_t {
    Varint = 0,
    SInt,
    Bool,
    Fixed64,
    Double,
    Fixed32,
    Float,
    String,
    Bytes,
    Message,
};

[[nodiscard]] int               wireOf(Kind k) noexcept;
[[nodiscard]] std::string_view  typeName(Kind k) noexcept;
[[nodiscard]] Color             colorFor(Kind k) noexcept;
[[nodiscard]] std::vector<Kind> kindsForWire(int wire);

struct Node {
    std::uint32_t                      field{1};
    Kind                               kind{Kind::Varint};
    std::uint64_t                      u{};
    std::vector<std::uint8_t>          raw;
    std::vector<std::unique_ptr<Node>> children;
    Node*                              parent{};

    std::size_t spanOffset{};
    std::size_t spanLen{};

    std::string name;
    std::string typeLabel;
    std::string valueLabel;

    bool expanded{true};
    bool valueExpanded{false};
};

using Span = ::CloverUIKit::HexSpan;

[[nodiscard]] bool looksLikeMessage(std::span<const std::uint8_t> data, int depth = 0) noexcept;

[[nodiscard]] bool parse(std::span<const std::uint8_t>       data,
                         std::vector<std::unique_ptr<Node>>& out,
                         std::size_t                         baseOffset = 0,
                         int                                 depth      = 0);

[[nodiscard]] std::vector<std::uint8_t> serialize(const std::vector<std::unique_ptr<Node>>& roots);

void collectSpans(const std::vector<std::unique_ptr<Node>>& roots, std::vector<Span>& out);

class TreeDocument {
public:
    bool parseFrom(std::span<const std::uint8_t> data);
    void clearAll();

    [[nodiscard]] std::vector<std::uint8_t>                 toBytes() const;
    [[nodiscard]] const std::vector<std::unique_ptr<Node>>& roots() const noexcept {
        return mRoots;
    }
    [[nodiscard]] std::vector<std::unique_ptr<Node>>& roots() noexcept {
        return mRoots;
    }
    [[nodiscard]] bool empty() const noexcept {
        return mRoots.empty();
    }

    Node* addField(Node* siblingOrNull, Kind kind = Kind::Varint);
    Node* addSubField(Node* parentMsg, Kind kind = Kind::Varint);
    bool  removeNode(Node* target);
    bool  changeKind(Node* target, Kind newKind);
    bool  editFieldNumber(Node* target, std::string_view text);
    bool  editValue(Node* target, std::string_view text);

    void applySchema(const Proto::SchemaSet& set, std::string_view rootMessage);
    void applySchemaOidb(const Proto::SchemaSet& set,
                         std::string_view        envelopeMsg,
                         std::uint32_t           bodyField,
                         std::string_view        bodyMsg);
    void clearSchemaLabels();

    [[nodiscard]] static std::string displayField(const Node& n);
    [[nodiscard]] static std::string displayType(const Node& n);
    [[nodiscard]] static std::string displayValue(const Node& n, bool forEdit = false);

private:
    static void applyMessageToNodes(const Proto::SchemaSet&             set,
                                    const Proto::MessageDef*            msg,
                                    std::vector<std::unique_ptr<Node>>& nodes,
                                    int                                 depth);
    static void clearLabelsRecursive(std::vector<std::unique_ptr<Node>>& nodes);
    static void fixParents(std::vector<std::unique_ptr<Node>>& nodes, Node* parent);

    std::vector<std::unique_ptr<Node>> mRoots;
};

} // namespace PacketHelper::UI::pb
