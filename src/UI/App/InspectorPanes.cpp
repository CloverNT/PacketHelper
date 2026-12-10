#include "App/InspectorPanes.hpp"

#include <algorithm>
#include <memory>
#include <utility>

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Json.hpp>
#include <CloverUIKit/Util/Utf.hpp>

#include "Data/SchemaStore.hpp"

namespace PacketHelper::UI {

namespace {

    void flattenPbNodes(const std::vector<std::unique_ptr<pb::Node>>& list,
                        const int                                     depth,
                        std::vector<TreeView::FlatRow>&               out) {
        const auto& tk = theme();
        for (const auto& up: list) {
            pb::Node&         n = *up;
            TreeView::FlatRow r;
            r.userPtr     = &n;
            r.depth       = depth;
            r.hasChildren = (n.kind == pb::Kind::Message && !n.children.empty());
            r.expanded    = n.expanded;
            r.wrapCol1    = n.valueExpanded && !r.hasChildren;
            r.col0        = pb::TreeDocument::displayField(n);
            r.col1        = pb::TreeDocument::displayValue(n, false);
            r.col2        = pb::TreeDocument::displayType(n);
            r.col0Color   = n.name.empty() ? tk.textPrimary : tk.accent;
            r.col1Color   = pb::colorFor(n.kind);
            r.col2Color   = tk.textSecondary;
            out.push_back(std::move(r));

            if (r.hasChildren && n.expanded) {
                flattenPbNodes(n.children, depth + 1, out);
            }
        }
    }

    void expandRec(std::vector<std::unique_ptr<pb::Node>>& list, const bool exp) {
        for (auto& up: list) {
            up->expanded = exp;
            expandRec(up->children, exp);
        }
    }

    pb::Node* findDeepestAtOffset(const std::vector<std::unique_ptr<pb::Node>>& list, const std::size_t off) noexcept {
        for (const auto& up: list) {
            if (off >= up->spanOffset && off < up->spanOffset + up->spanLen) {
                if (pb::Node* sub = findDeepestAtOffset(up->children, off)) {
                    up->expanded = true;
                    return sub;
                }
                return up.get();
            }
        }
        return nullptr;
    }

} // namespace

StructurePane::StructurePane() {
    mBtnExpand.setTooltip("全部展开");
    mBtnCollapse.setTooltip("全部折叠");
    mBtnExpand.onClick   = [this]() { setAllExpanded(true); };
    mBtnCollapse.onClick = [this]() { setAllExpanded(false); };

    mSchemaEdit.setClearButtonEnabled(true);
    mSchemaEdit.setPlaceholder("选择消息类型...");
    mSchemaEdit.onTextChanged = [this](const std::string&) {
        if (mApplyingAutoText)
            return;
        mAutoMapped = false;
        applyCurrentSchema();
        rebuildTreeRows();
        if (onSpansChanged)
            onSpansChanged();
    };

    mTree.setColumns({
            {"字段", 132.0f, 70.0f, false, FontRole::UiRegular},
            {"值", 168.0f, 80.0f, true, FontRole::Mono},
            {"类型", 108.0f, 58.0f, false, FontRole::MonoSmall},
    });
    mTree.setEmptyText("无 Protobuf 结构");

    mTree.onSelectionChanged = [this](int, void* const ptr) {
        if (const auto* n = static_cast<const pb::Node*>(ptr)) {
            if (onSpanSelected && n->spanLen > 0) {
                onSpanSelected(n->spanOffset, n->spanLen);
            }
        }
    };
    mTree.onToggleExpand = [this](int, void* const ptr) {
        if (auto* n = static_cast<pb::Node*>(ptr)) {
            n->expanded = !n->expanded;
            rebuildTreeRows();
        }
    };
    mTree.onDoubleClick = [this](int, int, void* const ptr) {
        if (auto* n = static_cast<pb::Node*>(ptr)) {
            if (n->kind == pb::Kind::Message && !n->children.empty()) {
                n->expanded = !n->expanded;
            } else {
                n->valueExpanded = !n->valueExpanded;
            }
            rebuildTreeRows();
        }
    };
    mTree.onContextMenu = [this](int, void* const ptr, const PointF scrPt) {
        showNodeMenu(static_cast<pb::Node*>(ptr), scrPt);
    };
    mTree.onCustomKey = [this](const Key key, const std::uint8_t mods) {
        if ((mods & ModCtrl) != 0 && key == Key::C) {
            if (const auto* n = static_cast<const pb::Node*>(mTree.selectedUserPtr()); n && mCtx) {
                Pal::setClipboardText(pb::TreeDocument::displayValue(*n, true), mCtx->window());
                return true;
            }
        }
        return false;
    };

    addChild(&mBtnExpand);
    addChild(&mBtnCollapse);
    addChild(&mSchemaEdit);
    addChild(&mTree);
}

void StructurePane::refreshSchemaCompletions() {
    mSchemaEdit.setCompletions(SchemaStore::instance().messageNames());
}

void StructurePane::refreshThemeColors() {
    rebuildTreeRows();
}

void StructurePane::clear() {
    mRawBytes.clear();
    mCommand.clear();
    mDoc.clearAll();
    mApplyingAutoText = true;
    mSchemaEdit.setText({}, false);
    mApplyingAutoText = false;
    rebuildTreeRows();
}

void StructurePane::inspectPayload(const std::span<const std::uint8_t> bytes,
                                   const std::string_view              command,
                                   const bool                          isSend) {
    mRawBytes.assign(bytes.begin(), bytes.end());
    mCommand = std::string(command);
    mIsSend  = isSend;

    mDoc.clearAll();
    if (!mRawBytes.empty()) {
        (void) mDoc.parseFrom(mRawBytes);
    }

    mApplyingAutoText = true;
    mAutoMapped       = false;
    std::string autoMsg;
    if (const CmdEntry* ce = SchemaStore::instance().findCmd(mCommand)) {
        const std::string& m = mIsSend ? ce->req : ce->resp;
        if (ce->oidb) {
            autoMsg     = m.empty() ? "Oidb" : ("Oidb:" + m);
            mAutoMapped = true;
        } else if (!m.empty()) {
            autoMsg     = m;
            mAutoMapped = true;
        }
    }
    mSchemaEdit.setText(autoMsg, false);
    mApplyingAutoText = false;

    applyCurrentSchema();
    rebuildTreeRows();
}

void StructurePane::applyCurrentSchema() {
    if (mDoc.empty())
        return;
    if (!mRawBytes.empty()) {
        (void) mDoc.parseFrom(mRawBytes);
    }
    const std::string spec = Util::trim(mSchemaEdit.text());
    if (spec.empty()) {
        return;
    }
    const auto& set = SchemaStore::instance().schemas();
    if (spec.starts_with("Oidb:")) {
        mDoc.applySchemaOidb(set, "Oidb", 4, spec.substr(5));
    } else if (spec.starts_with("OidbEnvelope:")) {
        mDoc.applySchemaOidb(set, "oidb.OidbEnvelope", 4, spec.substr(13));
    } else if (spec.starts_with("oidb.OidbEnvelope:")) {
        mDoc.applySchemaOidb(set, "oidb.OidbEnvelope", 4, spec.substr(18));
    } else if (spec == "Oidb" || spec == "OidbEnvelope" || spec == "oidb.OidbEnvelope") {
        mDoc.applySchemaOidb(set, "Oidb", 4, {});
    } else {
        mDoc.applySchema(set, spec);
    }
}

void StructurePane::rebuildTreeRows() {
    std::vector<TreeView::FlatRow> rows;
    if (!mDoc.empty()) {
        flattenPbNodes(mDoc.roots(), 0, rows);
    }
    mTree.setRows(std::move(rows));
    invalidate();
}

void StructurePane::setAllExpanded(const bool exp) {
    expandRec(mDoc.roots(), exp);
    rebuildTreeRows();
}

std::vector<pb::Span> StructurePane::currentSpans() const {
    std::vector<pb::Span> out;
    pb::collectSpans(mDoc.roots(), out);
    return out;
}

void StructurePane::selectNodeAtByteOffset(const std::size_t byteOffset) {
    if (pb::Node* hit = findDeepestAtOffset(mDoc.roots(), byteOffset)) {
        rebuildTreeRows();
        mTree.selectByUserPtr(hit, true);
    }
}

void StructurePane::showNodeMenu(pb::Node* const node, const PointF screenPt) {
    if (!mCtx || !mCtx->window())
        return;
    std::vector<MenuItem> items;
    if (node) {
        items.push_back(MenuItem::makeAction(
                "复制值(&V)",
                [this, node]() { Pal::setClipboardText(pb::TreeDocument::displayValue(*node, true), mCtx->window()); },
                "Ctrl+C",
                IconId::Copy));
        items.push_back(MenuItem::makeAction(
                "复制字段名(&F)",
                [this, node]() { Pal::setClipboardText(pb::TreeDocument::displayField(*node), mCtx->window()); },
                {},
                IconId::TextDoc));

        std::vector<MenuItem> kindSub;
        for (const pb::Kind k: pb::kindsForWire(pb::wireOf(node->kind))) {
            kindSub.push_back(MenuItem::makeCheck(std::string(pb::typeName(k)), node->kind == k, [this, node, k]() {
                if (mDoc.changeKind(node, k)) {
                    node->valueLabel.clear();
                    node->typeLabel.clear();
                    rebuildTreeRows();
                    if (onSpansChanged)
                        onSpansChanged();
                }
            }));
        }
        items.push_back(MenuItem::makeSubmenu("切换字段类型(&T)", std::move(kindSub), IconId::Structure));
        items.push_back(MenuItem::makeSeparator());
    }
    items.push_back(MenuItem::makeAction(
            "全部展开(&E)", [this]() { setAllExpanded(true); }, {}, IconId::ExpandAll, !mDoc.empty()));
    items.push_back(MenuItem::makeAction(
            "全部折叠(&C)", [this]() { setAllExpanded(false); }, {}, IconId::CollapseAll, !mDoc.empty()));

    mMenu.showAtScreen(mCtx->window(), screenPt, std::move(items));
}

void StructurePane::onLayout() {
    constexpr float kSubH = 30.0f;
    const float     y     = mRect.y + 3.0f;
    mBtnExpand.setRect({mRect.x + 6.0f, y, 24.0f, 24.0f});
    mBtnCollapse.setRect({mRect.x + 32.0f, y, 24.0f, 24.0f});
    mSchemaEdit.setRect({mRect.x + 64.0f, y, std::max(60.0f, mRect.w - 70.0f), 24.0f});
    mTree.setRect({mRect.x, mRect.y + kSubH, mRect.w, std::max(0.0f, mRect.h - kSubH)});
}

void StructurePane::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();
    canvas.fillRect(mRect, tk.panelSurface);

    mBtnExpand.paint(canvas);
    mBtnCollapse.paint(canvas);
    canvas.drawLine({mRect.x + 59.0f, mRect.y + 7.0f}, {mRect.x + 59.0f, mRect.y + 23.0f}, tk.strokeSubtle, 1.0f);
    mSchemaEdit.paint(canvas);
    canvas.drawLine({mRect.x, mRect.y + 29.5f}, {mRect.right(), mRect.y + 29.5f}, tk.strokeSubtle, 1.0f);

    mTree.paint(canvas);
}

BytesPane::BytesPane() {
    mHex.onByteClicked = [this](const std::size_t off) {
        if (onByteClicked)
            onByteClicked(off);
    };
    addChild(&mHex);
}

void BytesPane::setPayload(const std::span<const std::uint8_t> bytes, std::vector<pb::Span> spans) {
    mHex.setData(bytes, std::move(spans));
}

void BytesPane::updateSpans(std::vector<pb::Span> spans) {
    mHex.setSpans(std::move(spans));
}

void BytesPane::selectSpan(const std::size_t offset, const std::size_t len) {
    mHex.setSelection(offset, len, true);
}

void BytesPane::clear() {
    mHex.clear();
}

void BytesPane::onLayout() {
    mHex.setRect(mRect);
}

void BytesPane::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    mHex.paint(canvas);
}

TextPane::TextPane() {
    mBtnWrap.setChecked(true);
    mBtnWrap.onToggled = [this](const bool w) { mEdit.setWordWrap(w); };
    mBtnCopy.onClick   = [this]() {
        if (mCtx && !mEdit.text().empty()) {
            Pal::setClipboardText(mEdit.text(), mCtx->window());
        }
    };

    mEdit.setReadOnly(true);
    mEdit.setBorderless(true);
    mEdit.setFontRole(FontRole::Mono);
    mEdit.setWordWrap(true);
    mEdit.setPlaceholder("无载荷数据");

    addChild(&mBtnWrap);
    addChild(&mBtnCopy);
    addChild(&mEdit);
}

void TextPane::clear() {
    mModeBadge = "无数据";
    mEdit.setText({}, false);
    invalidate();
}

void TextPane::setPayload(const std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) {
        clear();
        return;
    }

    if (Util::isValidTextUtf8(bytes)) {
        const std::string_view sv(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        Util::JsonValue        jv;
        if (!sv.empty() && (sv.front() == '{' || sv.front() == '[') && Util::parseJson(sv, jv)) {
            mModeBadge = "JSON";
            mEdit.setText(Util::dumpJson(jv, true), false);
        } else {
            mModeBadge = "UTF-8 文本";
            mEdit.setText(std::string(sv), false);
        }
    } else {
        mModeBadge = "十六进制转储";
        mEdit.setText(Util::toHex(bytes, true), false);
    }
    invalidate();
}

void TextPane::onLayout() {
    constexpr float kSubH = 30.0f;
    const float     y     = mRect.y + 3.0f;
    mBtnCopy.setRect({mRect.right() - 74.0f, y, 68.0f, 24.0f});
    mBtnWrap.setRect({mRect.right() - 174.0f, y, 96.0f, 24.0f});
    mEdit.setRect({mRect.x, mRect.y + kSubH, mRect.w, std::max(0.0f, mRect.h - kSubH)});
}

void TextPane::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();
    canvas.fillRect(mRect, tk.panelSurface);

    canvas.drawText(mModeBadge,
                    {mRect.x + 10.0f, mRect.y, std::max(0.0f, mBtnWrap.rect().x - mRect.x - 16.0f), 30.0f},
                    FontRole::UiSmall,
                    tk.textSecondary,
                    HAlign::Left,
                    VAlign::Center,
                    true);
    mBtnWrap.paint(canvas);
    mBtnCopy.paint(canvas);
    canvas.drawLine({mRect.x, mRect.y + 29.5f}, {mRect.right(), mRect.y + 29.5f}, tk.strokeSubtle, 1.0f);

    mEdit.paint(canvas);
}

} // namespace PacketHelper::UI
