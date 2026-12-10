#include "Data/Protobuf.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Utf.hpp>

namespace PacketHelper::UI::pb {

namespace {

    bool readVarint(std::span<const std::uint8_t> data, std::size_t& pos, std::uint64_t& out) noexcept {
        out            = 0;
        int      shift = 0;
        unsigned count = 0;
        while (pos < data.size() && count < 10) {
            const std::uint8_t b = data[pos++];
            out |= static_cast<std::uint64_t>(b & 0x7Fu) << shift;
            if ((b & 0x80u) == 0) {
                return true;
            }
            shift += 7;
            ++count;
        }
        return false;
    }

    void writeVarint(std::vector<std::uint8_t>& out, std::uint64_t v) {
        while (v >= 0x80u) {
            out.push_back(static_cast<std::uint8_t>((v & 0x7Fu) | 0x80u));
            v >>= 7;
        }
        out.push_back(static_cast<std::uint8_t>(v));
    }

    std::int64_t zigZagDecode(const std::uint64_t n) noexcept {
        return static_cast<std::int64_t>((n >> 1) ^ (~(n & 1) + 1));
    }

    std::uint64_t zigZagEncode(const std::int64_t n) noexcept {
        return (static_cast<std::uint64_t>(n) << 1) ^ static_cast<std::uint64_t>(n >> 63);
    }

    void serializeList(const std::vector<std::unique_ptr<Node>>& list, std::vector<std::uint8_t>& out) {
        for (const auto& up: list) {
            const Node&         n = *up;
            const std::uint64_t tag =
                    (static_cast<std::uint64_t>(n.field) << 3) | static_cast<std::uint64_t>(wireOf(n.kind));
            writeVarint(out, tag);
            switch (n.kind) {
            case Kind::Varint:
            case Kind::SInt:
            case Kind::Bool:
                writeVarint(out, n.u);
                break;
            case Kind::Fixed64:
            case Kind::Double:
                for (int i = 0; i < 8; ++i) {
                    out.push_back(static_cast<std::uint8_t>((n.u >> (i * 8)) & 0xFFu));
                }
                break;
            case Kind::Fixed32:
            case Kind::Float:
                for (int i = 0; i < 4; ++i) {
                    out.push_back(static_cast<std::uint8_t>((n.u >> (i * 8)) & 0xFFu));
                }
                break;
            case Kind::String:
            case Kind::Bytes:
                writeVarint(out, n.raw.size());
                out.insert(out.end(), n.raw.begin(), n.raw.end());
                break;
            case Kind::Message: {
                std::vector<std::uint8_t> sub;
                serializeList(n.children, sub);
                writeVarint(out, sub.size());
                out.insert(out.end(), sub.begin(), sub.end());
                break;
            }
            }
        }
    }

    void collectSpansRec(const std::vector<std::unique_ptr<Node>>& list, std::vector<Span>& out) {
        for (const auto& up: list) {
            const Node& n = *up;
            if (n.kind == Kind::Message && !n.children.empty()) {

                const Color c = colorFor(Kind::Message);
                if (n.spanLen > 0) {
                    out.push_back({n.spanOffset, n.spanLen, c.withAlpha(46)});
                }
                collectSpansRec(n.children, out);
            } else if (n.spanLen > 0) {
                out.push_back({n.spanOffset, n.spanLen, colorFor(n.kind)});
            }
        }
    }

} // namespace

int wireOf(const Kind k) noexcept {
    switch (k) {
    case Kind::Varint:
    case Kind::SInt:
    case Kind::Bool:
        return 0;
    case Kind::Fixed64:
    case Kind::Double:
        return 1;
    case Kind::String:
    case Kind::Bytes:
    case Kind::Message:
        return 2;
    case Kind::Fixed32:
    case Kind::Float:
        return 5;
    }
    return 0;
}

std::string_view typeName(const Kind k) noexcept {
    switch (k) {
    case Kind::Varint:
        return "varint";
    case Kind::SInt:
        return "sint64";
    case Kind::Bool:
        return "bool";
    case Kind::Fixed64:
        return "fixed64";
    case Kind::Double:
        return "double";
    case Kind::Fixed32:
        return "fixed32";
    case Kind::Float:
        return "float";
    case Kind::String:
        return "string";
    case Kind::Bytes:
        return "bytes";
    case Kind::Message:
        return "message";
    }
    return "varint";
}

Color colorFor(const Kind k) noexcept {
    const auto& tk = theme();
    switch (k) {
    case Kind::Varint:
    case Kind::SInt:
        return tk.syntaxNumber;
    case Kind::Bool:
        return tk.syntaxBoolean;
    case Kind::Fixed64:
    case Kind::Fixed32:
    case Kind::Double:
    case Kind::Float:
        return Color::lerp(tk.syntaxNumber, tk.syntaxMessage, 0.38f);
    case Kind::String:
        return tk.syntaxString;
    case Kind::Bytes:
        return tk.syntaxBytes;
    case Kind::Message:
        return tk.syntaxMessage;
    }
    return tk.textSecondary;
}

std::vector<Kind> kindsForWire(const int wire) {
    switch (wire) {
    case 0:
        return {Kind::Varint, Kind::SInt, Kind::Bool};
    case 1:
        return {Kind::Fixed64, Kind::Double};
    case 2:
        return {Kind::String, Kind::Bytes, Kind::Message};
    case 5:
        return {Kind::Fixed32, Kind::Float};
    default:
        return {Kind::Varint};
    }
}

bool looksLikeMessage(std::span<const std::uint8_t> data, const int depth) noexcept {
    if (data.empty() || depth > 12) {
        return false;
    }
    std::size_t pos   = 0;
    int         count = 0;
    while (pos < data.size()) {
        std::uint64_t tag = 0;
        if (!readVarint(data, pos, tag) || tag == 0) {
            return false;
        }
        const std::uint64_t field = tag >> 3;
        const int           wire  = static_cast<int>(tag & 0x07u);
        if (field == 0 || field > 536870911u) {
            return false;
        }

        if (field > 65535u && data.size() < 64) {
            return false;
        }
        switch (wire) {
        case 0: {
            std::uint64_t v = 0;
            if (!readVarint(data, pos, v)) {
                return false;
            }
            break;
        }
        case 1:
            if (pos + 8 > data.size()) {
                return false;
            }
            pos += 8;
            break;
        case 2: {
            std::uint64_t len = 0;
            if (!readVarint(data, pos, len) || len > data.size() - pos) {
                return false;
            }
            pos += static_cast<std::size_t>(len);
            break;
        }
        case 5:
            if (pos + 4 > data.size()) {
                return false;
            }
            pos += 4;
            break;
        default:
            return false;
        }
        ++count;
    }
    return count > 0 && pos == data.size();
}

bool parse(std::span<const std::uint8_t>       data,
           std::vector<std::unique_ptr<Node>>& out,
           const std::size_t                   baseOffset,
           const int                           depth) {
    out.clear();
    if (data.empty() || depth > 16) {
        return false;
    }

    std::size_t pos = 0;
    while (pos < data.size()) {
        const std::size_t fieldStart = pos;
        std::uint64_t     tag        = 0;
        if (!readVarint(data, pos, tag) || tag == 0) {
            out.clear();
            return false;
        }
        const std::uint64_t fieldNum = tag >> 3;
        const int           wire     = static_cast<int>(tag & 0x07u);
        if (fieldNum == 0 || fieldNum > 536870911u) {
            out.clear();
            return false;
        }

        auto node        = std::make_unique<Node>();
        node->field      = static_cast<std::uint32_t>(fieldNum);
        node->spanOffset = baseOffset + fieldStart;

        switch (wire) {
        case 0: {
            std::uint64_t v = 0;
            if (!readVarint(data, pos, v)) {
                out.clear();
                return false;
            }
            node->kind = Kind::Varint;
            node->u    = v;
            break;
        }
        case 1: {
            if (pos + 8 > data.size()) {
                out.clear();
                return false;
            }
            std::uint64_t v = 0;
            for (int i = 0; i < 8; ++i) {
                v |= static_cast<std::uint64_t>(data[pos + i]) << (i * 8);
            }
            pos += 8;
            node->kind = Kind::Fixed64;
            node->u    = v;
            break;
        }
        case 2: {
            std::uint64_t len = 0;
            if (!readVarint(data, pos, len) || len > data.size() - pos) {
                out.clear();
                return false;
            }
            const std::size_t payloadOffset = baseOffset + pos;
            const auto        slice         = data.subspan(pos, static_cast<std::size_t>(len));
            node->raw.assign(slice.begin(), slice.end());
            pos += static_cast<std::size_t>(len);

            const bool validText = !slice.empty() && Util::isValidTextUtf8(slice);
            const bool validMsg  = !slice.empty() && looksLikeMessage(slice, depth + 1);
            if (validMsg && !validText) {
                if (parse(slice, node->children, payloadOffset, depth + 1)) {
                    node->kind = Kind::Message;
                    for (auto& ch: node->children) {
                        ch->parent = node.get();
                    }
                } else {
                    node->kind = Kind::Bytes;
                }
            } else if (validText) {
                node->kind = Kind::String;
            } else if (validMsg && parse(slice, node->children, payloadOffset, depth + 1)) {
                node->kind = Kind::Message;
                for (auto& ch: node->children) {
                    ch->parent = node.get();
                }
            } else {
                node->kind = slice.empty() ? Kind::Bytes : Kind::Bytes;
            }
            break;
        }
        case 5: {
            if (pos + 4 > data.size()) {
                out.clear();
                return false;
            }
            std::uint32_t v = 0;
            for (int i = 0; i < 4; ++i) {
                v |= static_cast<std::uint32_t>(data[pos + i]) << (i * 8);
            }
            pos += 4;
            node->kind = Kind::Fixed32;
            node->u    = v;
            break;
        }
        default:
            out.clear();
            return false;
        }

        node->spanLen = (baseOffset + pos) - node->spanOffset;
        out.push_back(std::move(node));
    }
    return !out.empty();
}

std::vector<std::uint8_t> serialize(const std::vector<std::unique_ptr<Node>>& roots) {
    std::vector<std::uint8_t> out;
    serializeList(roots, out);
    return out;
}

void collectSpans(const std::vector<std::unique_ptr<Node>>& roots, std::vector<Span>& out) {
    out.clear();
    collectSpansRec(roots, out);
}

bool TreeDocument::parseFrom(std::span<const std::uint8_t> data) {
    mRoots.clear();
    const bool ok = parse(data, mRoots, 0, 0);
    if (ok) {
        fixParents(mRoots, nullptr);
    }
    return ok;
}

void TreeDocument::clearAll() {
    mRoots.clear();
}

std::vector<std::uint8_t> TreeDocument::toBytes() const {
    return serialize(mRoots);
}

void TreeDocument::fixParents(std::vector<std::unique_ptr<Node>>& nodes, Node* const parent) {
    for (auto& up: nodes) {
        up->parent = parent;
        fixParents(up->children, up.get());
    }
}

Node* TreeDocument::addField(Node* const siblingOrNull, const Kind kind) {
    Node* parent = siblingOrNull ? siblingOrNull->parent : nullptr;
    auto& list   = parent ? parent->children : mRoots;

    std::uint32_t nextField = 1;
    for (const auto& item: list) {
        if (item->field >= nextField) {
            nextField = item->field + 1;
        }
    }

    auto n       = std::make_unique<Node>();
    n->field     = nextField;
    n->kind      = kind;
    n->parent    = parent;
    n->expanded  = true;
    Node* rawPtr = n.get();

    if (siblingOrNull != nullptr) {
        for (auto it = list.begin(); it != list.end(); ++it) {
            if (it->get() == siblingOrNull) {
                list.insert(std::next(it), std::move(n));
                return rawPtr;
            }
        }
    }
    list.push_back(std::move(n));
    return rawPtr;
}

Node* TreeDocument::addSubField(Node* const parentMsg, const Kind kind) {
    if (parentMsg == nullptr) {
        return addField(nullptr, kind);
    }
    if (parentMsg->kind != Kind::Message) {
        parentMsg->kind = Kind::Message;
    }
    parentMsg->expanded = true;

    std::uint32_t nextField = 1;
    for (const auto& item: parentMsg->children) {
        if (item->field >= nextField) {
            nextField = item->field + 1;
        }
    }
    auto n       = std::make_unique<Node>();
    n->field     = nextField;
    n->kind      = kind;
    n->parent    = parentMsg;
    n->expanded  = true;
    Node* rawPtr = n.get();
    parentMsg->children.push_back(std::move(n));
    return rawPtr;
}

bool TreeDocument::removeNode(Node* const target) {
    if (target == nullptr) {
        return false;
    }
    auto& list = target->parent ? target->parent->children : mRoots;
    for (auto it = list.begin(); it != list.end(); ++it) {
        if (it->get() == target) {
            list.erase(it);
            return true;
        }
    }
    return false;
}

bool TreeDocument::changeKind(Node* const target, const Kind newKind) {
    if (target == nullptr || target->kind == newKind) {
        return false;
    }
    const int oldWire = wireOf(target->kind);
    const int newWire = wireOf(newKind);

    if (oldWire == newWire) {
        if (target->kind == Kind::Message && newKind != Kind::Message) {
            target->raw = serialize(target->children);
        } else if (newKind == Kind::Message && target->children.empty() && !target->raw.empty()) {
            std::vector<std::unique_ptr<Node>> parsed;
            if (parse(target->raw, parsed, target->spanOffset, 1)) {
                target->children = std::move(parsed);
                fixParents(target->children, target);
            }
        }
        target->kind = newKind;
        return true;
    }

    target->kind = newKind;
    target->u    = 0;
    target->raw.clear();
    target->children.clear();
    return true;
}

bool TreeDocument::editFieldNumber(Node* const target, const std::string_view rawText) {
    if (target == nullptr) {
        return false;
    }
    const std::string trimmed = Util::trim(rawText);
    std::string_view  text    = trimmed;
    if (!text.empty() && text.front() == '#') {
        text.remove_prefix(1);
    }

    std::size_t digits = 0;
    while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') {
        ++digits;
    }
    if (digits == 0) {
        return false;
    }
    std::uint32_t num    = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + digits, num);
    if (ec != std::errc{} || num == 0 || num > 536870911u) {
        return false;
    }
    target->field = num;
    return true;
}

bool TreeDocument::editValue(Node* const target, const std::string_view text) {
    if (target == nullptr || target->kind == Kind::Message) {
        return false;
    }
    const std::string trimmed = Util::trim(text);
    switch (target->kind) {
    case Kind::Varint: {
        if (trimmed.empty()) {
            target->u = 0;
            return true;
        }
        if (trimmed.front() == '-') {
            std::int64_t sv    = 0;
            const auto [p, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), sv);
            if (ec != std::errc{} || p != trimmed.data() + trimmed.size()) {
                return false;
            }
            target->u = static_cast<std::uint64_t>(sv);
            return true;
        }
        int              base = 10;
        std::string_view sv   = trimmed;
        if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
            base = 16;
            sv.remove_prefix(2);
        }
        std::uint64_t uv   = 0;
        const auto [p, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), uv, base);
        if (ec != std::errc{} || p != sv.data() + sv.size()) {
            return false;
        }
        target->u = uv;
        return true;
    }
    case Kind::SInt: {
        std::int64_t sv    = 0;
        const auto [p, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), sv);
        if (ec != std::errc{} || p != trimmed.data() + trimmed.size()) {
            return false;
        }
        target->u = zigZagEncode(sv);
        return true;
    }
    case Kind::Bool: {
        if (Util::equalsInsensitive(trimmed, "true") || trimmed == "1") {
            target->u = 1;
            return true;
        }
        if (Util::equalsInsensitive(trimmed, "false") || trimmed == "0") {
            target->u = 0;
            return true;
        }
        return false;
    }
    case Kind::Fixed64: {
        int              base = 10;
        std::string_view sv   = trimmed;
        if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
            base = 16;
            sv.remove_prefix(2);
        }
        std::uint64_t uv   = 0;
        const auto [p, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), uv, base);
        if (ec != std::errc{} || p != sv.data() + sv.size()) {
            return false;
        }
        target->u = uv;
        return true;
    }
    case Kind::Fixed32: {
        int              base = 10;
        std::string_view sv   = trimmed;
        if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
            base = 16;
            sv.remove_prefix(2);
        }
        std::uint32_t uv   = 0;
        const auto [p, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), uv, base);
        if (ec != std::errc{} || p != sv.data() + sv.size()) {
            return false;
        }
        target->u = uv;
        return true;
    }
    case Kind::Double: {
        char*        endPtr = nullptr;
        const double dv     = std::strtod(trimmed.c_str(), &endPtr);
        if (endPtr == trimmed.c_str() || *endPtr != '\0') {
            return false;
        }
        std::uint64_t bits = 0;
        std::memcpy(&bits, &dv, sizeof(bits));
        target->u = bits;
        return true;
    }
    case Kind::Float: {
        char*       endPtr = nullptr;
        const float fv     = std::strtof(trimmed.c_str(), &endPtr);
        if (endPtr == trimmed.c_str() || *endPtr != '\0') {
            return false;
        }
        std::uint32_t bits = 0;
        std::memcpy(&bits, &fv, sizeof(bits));
        target->u = bits;
        return true;
    }
    case Kind::String:
        target->raw.assign(text.begin(), text.end());
        return true;
    case Kind::Bytes:
        target->raw = Util::parseHex(trimmed);
        return true;
    case Kind::Message:
        return false;
    }
    return false;
}

void TreeDocument::clearLabelsRecursive(std::vector<std::unique_ptr<Node>>& nodes) {
    for (auto& up: nodes) {
        up->name.clear();
        up->typeLabel.clear();
        up->valueLabel.clear();
        clearLabelsRecursive(up->children);
    }
}

void TreeDocument::clearSchemaLabels() {
    clearLabelsRecursive(mRoots);
}

void TreeDocument::applyMessageToNodes(const Proto::SchemaSet&             set,
                                       const Proto::MessageDef* const      msg,
                                       std::vector<std::unique_ptr<Node>>& nodes,
                                       const int                           depth) {
    if (msg == nullptr || depth > 20) {
        return;
    }

    for (auto& up: nodes) {
        Node&      n  = *up;
        const auto it = msg->fields.find(n.field);
        if (it == msg->fields.end()) {
            continue;
        }
        const Proto::FieldDef& fd = it->second;
        n.name                    = fd.name;

        const int w = wireOf(n.kind);
        if (fd.isMessage) {
            const Proto::MessageDef* subMsg = set.findMessage(fd.resolvedType);
            n.typeLabel                     = subMsg ? subMsg->shortName : fd.rawType;
            if (w == 2) {
                if (n.kind != Kind::Message && !n.raw.empty()) {
                    const std::size_t payloadOff =
                            n.spanOffset + (n.spanLen >= n.raw.size() ? (n.spanLen - n.raw.size()) : 0);
                    std::vector<std::unique_ptr<Node>> parsed;
                    if (parse(n.raw, parsed, payloadOff, depth + 1)) {
                        n.children = std::move(parsed);
                        fixParents(n.children, &n);
                        n.kind = Kind::Message;
                    }
                }
                if (n.kind == Kind::Message && subMsg != nullptr) {
                    applyMessageToNodes(set, subMsg, n.children, depth + 1);
                }
            }
        } else if (fd.isEnum) {
            const Proto::EnumDef* en = set.findEnum(fd.resolvedType);
            n.typeLabel              = en ? en->shortName : fd.rawType;
            if (w == 0 && en != nullptr) {
                const auto sv  = static_cast<std::int64_t>(n.u);
                const auto eit = en->values.find(sv);
                if (eit != en->values.end()) {
                    n.valueLabel = eit->second + " (" + std::to_string(sv) + ")";
                }
            }
        } else {
            n.typeLabel = fd.rawType;
            switch (fd.scalar) {
            case Proto::ScalarKind::Bool:
                if (w == 0)
                    n.kind = Kind::Bool;
                break;
            case Proto::ScalarKind::Sint32:
            case Proto::ScalarKind::Sint64:
                if (w == 0)
                    n.kind = Kind::SInt;
                break;
            case Proto::ScalarKind::Int32:
            case Proto::ScalarKind::Int64:
                if (w == 0 && static_cast<std::int64_t>(n.u) < 0) {
                    n.valueLabel = std::to_string(static_cast<std::int64_t>(n.u));
                }
                break;
            case Proto::ScalarKind::Double:
                if (w == 1)
                    n.kind = Kind::Double;
                break;
            case Proto::ScalarKind::Sfixed64:
                if (w == 1)
                    n.valueLabel = std::to_string(static_cast<std::int64_t>(n.u));
                break;
            case Proto::ScalarKind::Float:
                if (w == 5)
                    n.kind = Kind::Float;
                break;
            case Proto::ScalarKind::Sfixed32:
                if (w == 5)
                    n.valueLabel = std::to_string(static_cast<std::int32_t>(static_cast<std::uint32_t>(n.u)));
                break;
            case Proto::ScalarKind::String:
                if (w == 2 && n.kind == Kind::Bytes && Util::isValidTextUtf8(n.raw)) {
                    n.kind = Kind::String;
                }
                break;
            case Proto::ScalarKind::Bytes:
                if (w == 2 && n.kind == Kind::String) {
                    n.kind = Kind::Bytes;
                }
                break;
            default:
                break;
            }
        }
    }
}

void TreeDocument::applySchema(const Proto::SchemaSet& set, const std::string_view rootMessage) {
    clearSchemaLabels();
    if (rootMessage.empty()) {
        return;
    }
    if (const Proto::MessageDef* msg = set.findMessage(rootMessage)) {
        applyMessageToNodes(set, msg, mRoots, 0);
    }
}

void TreeDocument::applySchemaOidb(const Proto::SchemaSet& set,
                                   const std::string_view  envelopeMsg,
                                   const std::uint32_t     bodyField,
                                   const std::string_view  bodyMsg) {
    clearSchemaLabels();
    const Proto::MessageDef* env = set.findMessage(envelopeMsg);
    if (env == nullptr && (envelopeMsg == "Oidb" || envelopeMsg == "OidbEnvelope")) {
        env = set.findMessage("oidb.OidbEnvelope");
        if (env == nullptr) {
            env = set.findMessage("OidbEnvelope");
        }
    }
    if (env != nullptr) {
        applyMessageToNodes(set, env, mRoots, 0);
    }
    if (bodyMsg.empty()) {
        return;
    }
    const Proto::MessageDef* inner = set.findMessage(bodyMsg);
    if (inner == nullptr) {
        return;
    }
    for (auto& up: mRoots) {
        Node& n = *up;
        if (n.field == bodyField && wireOf(n.kind) == 2) {
            if (n.kind != Kind::Message && !n.raw.empty()) {
                const std::size_t payloadOff =
                        n.spanOffset + (n.spanLen >= n.raw.size() ? (n.spanLen - n.raw.size()) : 0);
                std::vector<std::unique_ptr<Node>> parsed;
                if (parse(n.raw, parsed, payloadOff, 1)) {
                    n.children = std::move(parsed);
                    fixParents(n.children, &n);
                    n.kind = Kind::Message;
                }
            }
            n.typeLabel = inner->shortName;
            if (n.kind == Kind::Message) {
                applyMessageToNodes(set, inner, n.children, 1);
            }
        }
    }
}

std::string TreeDocument::displayField(const Node& n) {
    if (n.name.empty()) {
        return "#" + std::to_string(n.field);
    }
    return "#" + std::to_string(n.field) + "  " + n.name;
}

std::string TreeDocument::displayType(const Node& n) {
    if (!n.typeLabel.empty()) {
        return n.typeLabel;
    }
    return std::string(typeName(n.kind));
}

std::string TreeDocument::displayValue(const Node& n, const bool forEdit) {
    if (!forEdit && !n.valueLabel.empty()) {
        return n.valueLabel;
    }
    char buf[96]{};
    switch (n.kind) {
    case Kind::Varint: {
        const auto sv = static_cast<std::int64_t>(n.u);
        if (!forEdit && sv < 0 && sv >= -999999999999LL) {
            std::snprintf(
                    buf, sizeof(buf), "%llu (%lld)", static_cast<unsigned long long>(n.u), static_cast<long long>(sv));
            return buf;
        }
        std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(n.u));
        return buf;
    }
    case Kind::SInt:
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(zigZagDecode(n.u)));
        return buf;
    case Kind::Bool:
        return n.u != 0 ? "true" : "false";
    case Kind::Fixed64:
        std::snprintf(buf, sizeof(buf), "0x%016llX", static_cast<unsigned long long>(n.u));
        return buf;
    case Kind::Fixed32:
        std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned int>(n.u & 0xFFFFFFFFu));
        return buf;
    case Kind::Double: {
        double dv = 0.0;
        std::memcpy(&dv, &n.u, sizeof(dv));
        std::snprintf(buf, sizeof(buf), "%.12g", dv);
        return buf;
    }
    case Kind::Float: {
        const auto fvBits = static_cast<std::uint32_t>(n.u & 0xFFFFFFFFu);
        float      fv     = 0.0f;
        std::memcpy(&fv, &fvBits, sizeof(fv));
        std::snprintf(buf, sizeof(buf), "%.7g", static_cast<double>(fv));
        return buf;
    }
    case Kind::String:
        return std::string(reinterpret_cast<const char*>(n.raw.data()), n.raw.size());
    case Kind::Bytes: {
        if (forEdit) {
            return Util::toHex(n.raw, true);
        }
        constexpr std::size_t kPreviewMax = 48;
        const std::size_t     take        = std::min(n.raw.size(), kPreviewMax);
        std::string           hex         = Util::toHex(std::span<const std::uint8_t>(n.raw.data(), take), true);
        if (n.raw.size() > kPreviewMax) {
            hex += " … (共 " + std::to_string(n.raw.size()) + " 字节)";
        } else if (n.raw.empty()) {
            hex = "(0 字节)";
        }
        return hex;
    }
    case Kind::Message:
        return "{" + std::to_string(n.children.size()) + " 个字段}";
    }
    return {};
}

} // namespace PacketHelper::UI::pb
