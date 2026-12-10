#include "App/ComposerView.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <utility>

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Utf.hpp>

#include "Data/OutputLog.hpp"
#include "Data/SchemaStore.hpp"

namespace PacketHelper::UI {

namespace {

    void flattenEditNodes(const std::vector<std::unique_ptr<pb::Node>>& list,
                          const int                                     depth,
                          std::vector<TreeView::FlatRow>&               out) {
        const auto& tk = theme();
        for (const auto& up: list) {
            pb::Node&         n = *up;
            TreeView::FlatRow r;
            r.userPtr     = &n;
            r.depth       = depth;
            r.hasChildren = (n.kind == pb::Kind::Message);
            r.expanded    = n.expanded;
            r.col0        = pb::TreeDocument::displayField(n);
            r.col1        = pb::TreeDocument::displayValue(n, false);
            r.col2        = pb::TreeDocument::displayType(n);
            r.col0Color   = n.name.empty() ? tk.textPrimary : tk.accent;
            r.col1Color   = pb::colorFor(n.kind);
            r.col2Color   = tk.textSecondary;
            out.push_back(std::move(r));
            if (r.hasChildren && n.expanded) {
                flattenEditNodes(n.children, depth + 1, out);
            }
        }
    }

} // namespace

ComposerView::ComposerView(SendWorker* const worker) : mWorker(worker) {
    mCmdEdit.setClearButtonEnabled(true);
    mCmdEdit.setFontRole(FontRole::Mono);
    mCmdEdit.setPlaceholder("输入 SSO 命令（如 OidbSvcTrpcTcp.0x...）");
    mCmdEdit.onEditingFinished = [this]() {
        if (Util::trim(mReqSchemaEdit.text()).empty()) {
            if (const CmdEntry* ce = SchemaStore::instance().findCmd(Util::trim(mCmdEdit.text()))) {
                if (ce->oidb) {
                    mReqSchemaEdit.setText(ce->req.empty() ? "Oidb" : ("Oidb:" + ce->req), false);
                } else if (!ce->req.empty()) {
                    mReqSchemaEdit.setText(ce->req, false);
                }
                applyReqSchema();
                rebuildReqTree();
            }
        }
    };

    mSendBtn.onPrimaryClick = [this]() { doSend(true); };
    mSendBtn.setMenuItems({
            MenuItem::makeAction(
                    "发送并等待响应(&W)", [this]() { doSend(true); }, {}, IconId::SendWait),
            MenuItem::makeAction(
                    "仅发送(&S)", [this]() { doSend(false); }, {}, IconId::EditResend),
    });

    mBtnAddField.onClick = [this]() {
        auto*     sel     = static_cast<pb::Node*>(mReqTree.selectedUserPtr());
        pb::Node* created = mReqDoc.addField(sel, pb::Kind::Varint);
        applyReqSchema();
        rebuildReqTree();
        mReqTree.selectByUserPtr(created, true);
    };
    mBtnAddSub.onClick = [this]() {
        auto*     sel     = static_cast<pb::Node*>(mReqTree.selectedUserPtr());
        pb::Node* created = mReqDoc.addSubField(sel, pb::Kind::Varint);
        applyReqSchema();
        rebuildReqTree();
        mReqTree.selectByUserPtr(created, true);
    };
    mBtnDelNode.onClick = [this]() {
        if (auto* sel = static_cast<pb::Node*>(mReqTree.selectedUserPtr())) {
            mReqDoc.removeNode(sel);
            rebuildReqTree();
        }
    };

    mReqSchemaEdit.setClearButtonEnabled(true);
    mReqSchemaEdit.setPlaceholder("选择请求消息类型...");
    mReqSchemaEdit.onTextChanged = [this](const std::string&) {
        applyReqSchema();
        rebuildReqTree();
    };

    mReqTree.setColumns({
            {"字段", 148.0f, 80.0f, false, FontRole::UiRegular},
            {"值", 220.0f, 90.0f, true, FontRole::Mono},
            {"类型", 96.0f, 64.0f, false, FontRole::MonoSmall},
    });
    mReqTree.setEmptyText("暂无字段。点击“字段”添加，或切换至“十六进制 / UTF-8 文本”输入载荷。");
    mReqTree.onToggleExpand = [this](int, void* const ptr) {
        if (auto* n = static_cast<pb::Node*>(ptr)) {
            n->expanded = !n->expanded;
            rebuildReqTree();
        }
    };
    mReqTree.onDoubleClick = [this](const int r, const int c, void* const ptr) { handleReqTreeDoubleClick(r, c, ptr); };
    mReqTree.onContextMenu = [this](int, void* const ptr, const PointF scr) {
        showReqTreeMenu(static_cast<pb::Node*>(ptr), scr);
    };
    mReqTree.onCustomKey = [this](const Key key, std::uint8_t) {
        if (key == Key::Delete) {
            mBtnDelNode.onClick();
            return true;
        }
        return false;
    };

    mReqHexEdit.setBorderless(true);
    mReqHexEdit.setFontRole(FontRole::Mono);
    mReqHexEdit.setWordWrap(true);
    mReqHexEdit.setPlaceholder("输入十六进制字节（如 08 01 12 04 74 65 73 74）...");
    mReqHexEdit.setVisible(false);

    mReqUtf8Edit.setBorderless(true);
    mReqUtf8Edit.setFontRole(FontRole::Mono);
    mReqUtf8Edit.setWordWrap(true);
    mReqUtf8Edit.setPlaceholder("输入 UTF-8 文本载荷...");
    mReqUtf8Edit.setVisible(false);

    mRespInfo.setStatus(InfoBar::Severity::Info, "填写 SSO 命令与载荷后点击“发送并等待”");

    mRespStruct.onSpanSelected = [this](const std::size_t off, const std::size_t len) {
        mRespBytes.selectSpan(off, len);
    };
    mRespStruct.onSpansChanged = [this]() { mRespBytes.updateSpans(mRespStruct.currentSpans()); };
    mRespBytes.onByteClicked   = [this](const std::size_t off) { mRespStruct.selectNodeAtByteOffset(off); };

    refreshCompletions();
    switchRespTab(0);

    for (Widget* w: std::initializer_list<Widget*>{&mCmdEdit,
                                                   &mTimeoutSpin,
                                                   &mSendBtn,
                                                   &mBtnAddField,
                                                   &mBtnAddSub,
                                                   &mBtnDelNode,
                                                   &mReqSchemaEdit,
                                                   &mReqTree,
                                                   &mReqHexEdit,
                                                   &mReqUtf8Edit,
                                                   &mRespInfo,
                                                   &mRespStruct,
                                                   &mRespBytes,
                                                   &mRespText}) {
        addChild(w);
    }
}

void ComposerView::refreshCompletions() {
    mCmdEdit.setCompletions(SchemaStore::instance().knownCommands());
    mReqSchemaEdit.setCompletions(SchemaStore::instance().messageNames());
    mRespStruct.refreshSchemaCompletions();
}

void ComposerView::refreshThemeColors() {
    rebuildReqTree();
    mRespStruct.refreshThemeColors();
    mRespBytes.updateSpans(mRespStruct.currentSpans());
}

void ComposerView::loadFromPacket(const PacketRecord& rec) {
    mCmdEdit.setText(rec.command, false);
    mReqHexEdit.setText(Util::toHex(rec.body, true), false);
    mReqUtf8Edit.setText(Util::isValidTextUtf8(rec.body)
                                 ? std::string(reinterpret_cast<const char*>(rec.body.data()), rec.body.size())
                                 : std::string{},
                         false);

    if (!rec.body.empty() && mReqDoc.parseFrom(rec.body)) {
        mReqMode = ReqMode::ProtoTree;
        if (const CmdEntry* ce = SchemaStore::instance().findCmd(rec.command)) {
            const std::string& m = rec.isSend() ? ce->req : ce->resp;
            if (ce->oidb) {
                mReqSchemaEdit.setText(m.empty() ? "Oidb" : ("Oidb:" + m), false);
            } else if (!m.empty()) {
                mReqSchemaEdit.setText(m, false);
            }
        }
        applyReqSchema();
        rebuildReqTree();
    } else if (!rec.body.empty() && Util::isValidTextUtf8(rec.body)) {
        mReqMode = ReqMode::Utf8Text;
    } else {
        mReqMode = ReqMode::HexText;
    }

    mReqTree.setVisible(mReqMode == ReqMode::ProtoTree);
    mReqHexEdit.setVisible(mReqMode == ReqMode::HexText);
    mReqUtf8Edit.setVisible(mReqMode == ReqMode::Utf8Text);
    mBtnAddField.setVisible(mReqMode == ReqMode::ProtoTree);
    mBtnAddSub.setVisible(mReqMode == ReqMode::ProtoTree);
    mBtnDelNode.setVisible(mReqMode == ReqMode::ProtoTree);
    mReqSchemaEdit.setVisible(mReqMode == ReqMode::ProtoTree);

    if (rec.isO3()) {
        mRespInfo.setStatus(InfoBar::Severity::Warning, "源数据包来自 o3 通道，当前仅支持通过 SSO 通道发送请求");
    }
    onLayout();
    invalidate();
}

std::vector<std::uint8_t> ComposerView::buildRequestBytes() const {
    switch (mReqMode) {
    case ReqMode::ProtoTree:
        return mReqDoc.toBytes();
    case ReqMode::HexText:
        return Util::parseHex(mReqHexEdit.text());
    case ReqMode::Utf8Text: {
        const auto& s = mReqUtf8Edit.text();
        return std::vector<std::uint8_t>(s.begin(), s.end());
    }
    }
    return {};
}

void ComposerView::switchReqMode(const ReqMode newMode) {
    if (mReqMode == newMode)
        return;
    mReqTree.commitOrCancelInlineEdit(true);

    const std::vector<std::uint8_t> curBytes = buildRequestBytes();
    mReqMode                                 = newMode;

    if (newMode == ReqMode::ProtoTree) {
        if (!curBytes.empty()) {
            if (!mReqDoc.parseFrom(curBytes)) {
                mRespInfo.setStatus(InfoBar::Severity::Warning, "当前字节无法解析为 Protobuf 结构，已保留原字段树");
            } else {
                applyReqSchema();
            }
        } else {
            mReqDoc.clearAll();
        }
        rebuildReqTree();
    } else if (newMode == ReqMode::HexText) {
        mReqHexEdit.setText(Util::toHex(curBytes, true), false);
    } else if (newMode == ReqMode::Utf8Text) {
        mReqUtf8Edit.setText(std::string(reinterpret_cast<const char*>(curBytes.data()), curBytes.size()), false);
    }

    mReqTree.setVisible(mReqMode == ReqMode::ProtoTree);
    mReqHexEdit.setVisible(mReqMode == ReqMode::HexText);
    mReqUtf8Edit.setVisible(mReqMode == ReqMode::Utf8Text);
    mBtnAddField.setVisible(mReqMode == ReqMode::ProtoTree);
    mBtnAddSub.setVisible(mReqMode == ReqMode::ProtoTree);
    mBtnDelNode.setVisible(mReqMode == ReqMode::ProtoTree);
    mReqSchemaEdit.setVisible(mReqMode == ReqMode::ProtoTree);

    onLayout();
    invalidate();
}

void ComposerView::applyReqSchema() {
    const std::string spec = Util::trim(mReqSchemaEdit.text());
    if (spec.empty()) {
        mReqDoc.clearSchemaLabels();
        return;
    }
    const auto& set = SchemaStore::instance().schemas();
    if (spec.starts_with("Oidb:")) {
        mReqDoc.applySchemaOidb(set, "Oidb", 4, spec.substr(5));
    } else if (spec.starts_with("OidbEnvelope:")) {
        mReqDoc.applySchemaOidb(set, "oidb.OidbEnvelope", 4, spec.substr(13));
    } else if (spec.starts_with("oidb.OidbEnvelope:")) {
        mReqDoc.applySchemaOidb(set, "oidb.OidbEnvelope", 4, spec.substr(18));
    } else if (spec == "Oidb" || spec == "OidbEnvelope" || spec == "oidb.OidbEnvelope") {
        mReqDoc.applySchemaOidb(set, "Oidb", 4, {});
    } else {
        mReqDoc.applySchema(set, spec);
    }
}

void ComposerView::rebuildReqTree() {
    std::vector<TreeView::FlatRow> rows;
    flattenEditNodes(mReqDoc.roots(), 0, rows);
    mReqTree.setRows(std::move(rows));
    invalidate();
}

void ComposerView::handleReqTreeDoubleClick(const int rowIdx, const int colIdx, void* const ptr) {
    auto* node = static_cast<pb::Node*>(ptr);
    if (!node)
        return;

    if (colIdx == 0) {
        mReqTree.beginInlineTextEdit(rowIdx, 0, std::to_string(node->field), [this, node](const std::string& s) {
            if (mReqDoc.editFieldNumber(node, s)) {
                applyReqSchema();
                rebuildReqTree();
            }
        });
    } else if (colIdx == 1) {
        if (node->kind == pb::Kind::Message) {
            node->expanded = !node->expanded;
            rebuildReqTree();
            return;
        }
        mReqTree.beginInlineTextEdit(
                rowIdx, 1, pb::TreeDocument::displayValue(*node, true), [this, node](const std::string& s) {
                    if (mReqDoc.editValue(node, s)) {
                        node->valueLabel.clear();
                        rebuildReqTree();
                    }
                });
    } else if (colIdx == 2) {
        const std::vector<pb::Kind> allKinds = {pb::Kind::Varint,
                                                pb::Kind::SInt,
                                                pb::Kind::Bool,
                                                pb::Kind::Fixed64,
                                                pb::Kind::Double,
                                                pb::Kind::Fixed32,
                                                pb::Kind::Float,
                                                pb::Kind::String,
                                                pb::Kind::Bytes,
                                                pb::Kind::Message};
        std::vector<std::string>    names;
        int                         curIdx = 0;
        for (int i = 0; i < static_cast<int>(allKinds.size()); ++i) {
            if (allKinds[i] == node->kind)
                curIdx = i;
            names.emplace_back(pb::typeName(allKinds[i]));
        }
        mReqTree.beginInlineComboEdit(rowIdx, 2, std::move(names), curIdx, [this, node, allKinds](const int picked) {
            if (picked >= 0 && picked < static_cast<int>(allKinds.size())) {
                mReqDoc.changeKind(node, allKinds[picked]);
                node->typeLabel.clear();
                node->valueLabel.clear();
                rebuildReqTree();
            }
        });
    }
}

void ComposerView::showReqTreeMenu(pb::Node* const node, const PointF screenPt) {
    if (!mCtx || !mCtx->window())
        return;
    std::vector<MenuItem> items;
    items.push_back(MenuItem::makeAction("添加字段(&F)", [this]() { mBtnAddField.onClick(); }, {}, IconId::Add));
    if (node) {
        items.push_back(
                MenuItem::makeAction("添加子字段(&S)", [this]() { mBtnAddSub.onClick(); }, {}, IconId::AddChild));
        items.push_back(MenuItem::makeAction(
                "复制字段值(&C)",
                [this, node]() { Pal::setClipboardText(pb::TreeDocument::displayValue(*node, true), mCtx->window()); },
                {},
                IconId::Copy));
        items.push_back(MenuItem::makeSeparator());
        items.push_back(
                MenuItem::makeAction("删除字段(&D)", [this]() { mBtnDelNode.onClick(); }, "Del", IconId::Delete));
    }
    mReqMenu.showAtScreen(mCtx->window(), screenPt, std::move(items));
}

void ComposerView::doSend(const bool waitResponse) {
    if (!mWorker)
        return;
    mReqTree.commitOrCancelInlineEdit(true);

    const std::string cmd = Util::trim(mCmdEdit.text());
    if (cmd.empty()) {
        mRespInfo.setStatus(InfoBar::Severity::Error, "请输入 SSO 命令");
        mCmdEdit.focus();
        return;
    }

    std::vector<std::uint8_t> body  = buildRequestBytes();
    const std::uint64_t       reqId = SendWorker::nextRequestId();
    mPendingReqId                   = reqId;
    mSendStartTime                  = std::chrono::steady_clock::now();

    if (waitResponse) {
        const int timeoutMs = mTimeoutSpin.value();
        mSendBtn.setEnabled(false);
        char buf[160]{};
        std::snprintf(buf, sizeof(buf), "等待响应：%s（%zu 字节，超时 %d ms）...", cmd.c_str(), body.size(), timeoutMs);
        mRespInfo.setStatus(InfoBar::Severity::Info, buf);
        logSend("发送请求并等待响应：" + cmd + " (" + std::to_string(body.size()) + " B)");
        mWorker->enqueueCall(reqId, cmd, std::move(body), timeoutMs);
    } else {
        mRespInfo.setStatus(InfoBar::Severity::Info, "正在发送：" + cmd + " ...");
        logSend("发送请求：" + cmd + " (" + std::to_string(body.size()) + " B)");
        mWorker->enqueueSend(reqId, cmd, std::move(body));
    }
}

bool ComposerView::handleSendResult(const SendWorker::Result& res) {
    if (res.id != mPendingReqId) {
        return false;
    }
    mSendBtn.setEnabled(true);

    const auto elapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - mSendStartTime)
                    .count();

    if (!res.isCall) {
        if (res.ok) {
            char buf[160]{};
            std::snprintf(buf, sizeof(buf), "已发送请求（Seq：%u）", res.seq);
            mRespInfo.setStatus(InfoBar::Severity::Success, buf);
            logSend(buf);
        } else {
            mRespInfo.setStatus(InfoBar::Severity::Error, "发送失败：发送通道未就绪");
            logSend("发送失败：发送通道未就绪");
        }
        return true;
    }

    if (res.ok) {
        char buf[196]{};
        std::snprintf(buf,
                      sizeof(buf),
                      "收到响应 — Seq：%u · 耗时：%lld ms · 载荷：%zu 字节",
                      res.seq,
                      static_cast<long long>(elapsedMs),
                      res.body.size());
        mRespInfo.setStatus(InfoBar::Severity::Success, buf);
        logSend(std::string("收到响应：") + res.command + " (" + std::to_string(res.body.size()) + " B, " +
                std::to_string(elapsedMs) + " ms)");

        const std::string cmd = res.command.empty() ? Util::trim(mCmdEdit.text()) : res.command;
        mRespStruct.inspectPayload(res.body, cmd, false);
        mRespBytes.setPayload(res.body, mRespStruct.currentSpans());
        mRespText.setPayload(res.body);
    } else {
        char buf[160]{};
        std::snprintf(buf, sizeof(buf), "请求超时或发送通道未就绪（耗时 %lld ms）", static_cast<long long>(elapsedMs));
        mRespInfo.setStatus(InfoBar::Severity::Error, buf);
        logSend("请求超时或失败：" + Util::trim(mCmdEdit.text()));
    }
    invalidate();
    return true;
}

void ComposerView::switchRespTab(const int idx) {
    mRespTab = std::clamp(idx, 0, 2);
    mRespStruct.setVisible(mRespTab == 0);
    mRespBytes.setVisible(mRespTab == 1);
    mRespText.setVisible(mRespTab == 2);
    onLayout();
    invalidate();
}

void ComposerView::onLayout() {
    constexpr float kTopBarH = 34.0f;
    const float     topY     = mRect.y + 5.0f;

    const float sendW    = 136.0f;
    const float spinW    = 100.0f;
    const float sendX    = mRect.right() - sendW - 8.0f;
    const float spinX    = sendX - spinW - 8.0f;
    const float cmdEditX = mRect.x + 54.0f;
    const float cmdEditW = std::max(100.0f, spinX - 48.0f - cmdEditX);

    mCmdEdit.setRect({cmdEditX, topY, cmdEditW, 24.0f});
    mTimeoutSpin.setRect({spinX, topY, spinW, 24.0f});
    mSendBtn.setRect({sendX, topY, sendW, 24.0f});

    const float remainH = std::max(120.0f, mRect.h - kTopBarH);
    const float reqH    = std::clamp(std::floor(remainH * mReqRatio), 112.0f, std::max(112.0f, remainH - 122.0f));
    const float reqTop  = mRect.y + kTopBarH;

    const auto measureSubTabW = [this](const std::string_view lbl) -> float {
        const float tw = mCtx ? mCtx->measureText(lbl, FontRole::UiMedium).w : static_cast<float>(lbl.size()) * 5.2f;
        return 12.0f + 15.0f + 7.0f + std::ceil(tw) + 12.0f;
    };

    constexpr float   kSubTabBarH  = 28.0f;
    const char* const reqLabels[3] = {"Protobuf 树", "十六进制", "UTF-8 文本"};
    float             rx           = mRect.x + 8.0f;
    for (int i = 0; i < 3; ++i) {
        const float w   = measureSubTabW(reqLabels[i]);
        mReqTabRects[i] = {rx, reqTop + 2.0f, w, kSubTabBarH - 2.0f};
        rx += w + 4.0f;
    }
    mReqDividerX = rx + 4.0f;

    float tx = mReqDividerX + 8.0f;
    mBtnAddField.setRect({tx, reqTop + 2.5f, 68.0f, 23.0f});
    tx += 72.0f;
    mBtnAddSub.setRect({tx, reqTop + 2.5f, 82.0f, 23.0f});
    tx += 86.0f;
    mBtnDelNode.setRect({tx, reqTop + 2.5f, 68.0f, 23.0f});
    tx += 74.0f;
    mReqSchemaEdit.setRect({tx, reqTop + 2.5f, std::max(60.0f, mRect.right() - tx - 8.0f), 23.0f});

    const RectF reqBody{mRect.x, reqTop + kSubTabBarH, mRect.w, std::max(0.0f, reqH - kSubTabBarH)};
    mReqTree.setRect(reqBody);
    mReqHexEdit.setRect(reqBody);
    mReqUtf8Edit.setRect(reqBody);

    mSplitterRect = {mRect.x, reqTop + reqH, mRect.w, 4.0f};

    const float respTop = mSplitterRect.bottom();
    const float respH   = std::max(0.0f, mRect.bottom() - respTop);
    mRespInfo.setRect({mRect.x + 8.0f, respTop + 3.0f, std::max(0.0f, mRect.w - 16.0f), 24.0f});

    const float       rStripY       = respTop + 30.0f;
    const char* const respLabels[3] = {"响应结构", "响应字节", "响应文本"};
    float             bx            = mRect.x + 8.0f;
    for (int i = 0; i < 3; ++i) {
        const float w    = measureSubTabW(respLabels[i]);
        mRespTabRects[i] = {bx, rStripY + 2.0f, w, kSubTabBarH - 2.0f};
        bx += w + 4.0f;
    }

    const RectF respBody{mRect.x, rStripY + kSubTabBarH, mRect.w, std::max(0.0f, respH - 30.0f - kSubTabBarH)};
    mRespStruct.setRect(respBody);
    mRespBytes.setRect(respBody);
    mRespText.setRect(respBody);
}

void ComposerView::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();

    canvas.fillRect(mRect, tk.editorSurface);

    canvas.fillRect({mRect.x, mRect.y, mRect.w, 34.0f}, tk.panelSurface);
    canvas.drawText("命令：",
                    {mRect.x + 8.0f, mRect.y + 5.0f, 46.0f, 24.0f},
                    FontRole::UiRegular,
                    tk.textSecondary,
                    HAlign::Left,
                    VAlign::Center,
                    false);
    canvas.drawText("超时：",
                    {mTimeoutSpin.rect().x - 42.0f, mRect.y + 5.0f, 40.0f, 24.0f},
                    FontRole::UiRegular,
                    tk.textSecondary,
                    HAlign::Right,
                    VAlign::Center,
                    false);
    canvas.drawLine({mRect.x, mRect.y + 33.5f}, {mRect.right(), mRect.y + 33.5f}, tk.strokeSubtle, 1.0f);

    const float reqBarY = mRect.y + 34.0f;
    canvas.fillRect({mRect.x, reqBarY, mRect.w, 28.0f}, tk.headerSurface);
    canvas.drawLine({mRect.x, reqBarY + 27.5f}, {mRect.right(), reqBarY + 27.5f}, tk.strokeSubtle, 1.0f);

    const IconId      subIcons[3]  = {IconId::Structure, IconId::HexBytes, IconId::TextDoc};
    const char* const reqLabels[3] = {"Protobuf 树", "十六进制", "UTF-8 文本"};
    const int         actReq       = static_cast<int>(mReqMode);
    for (int i = 0; i < 3; ++i) {
        const bool  act = (actReq == i);
        const RectF tr  = mReqTabRects[i];
        const float hov = mReqTabHover[i].approach((!act && mHoverReqTab == i) ? 1.0f : 0.0f, 22.0f);
        if (act) {
            canvas.fillTopRoundedRect({tr.x, tr.y, tr.w, tr.h + 1.0f}, 4.0f, tk.editorSurface);
            canvas.drawLine({tr.x, tr.y + 3.5f}, {tr.x, tr.bottom()}, tk.strokeSubtle, 1.0f);
            canvas.drawLine({tr.right(), tr.y + 3.5f}, {tr.right(), tr.bottom()}, tk.strokeSubtle, 1.0f);
        } else if (hov > 0.01f) {
            canvas.fillTopRoundedRect(tr, 4.0f, tk.subtleHover.withAlphaScale(hov));
        }
        Icons::draw(canvas, subIcons[i], {tr.x + 12.0f, tr.y, 15.0f, tr.h}, act ? tk.accent : tk.textSecondary, 1.2f);
        canvas.drawText(reqLabels[i],
                        {tr.x + 34.0f, tr.y, std::max(0.0f, tr.w - 44.0f), tr.h},
                        act ? FontRole::UiMedium : FontRole::UiRegular,
                        act ? tk.textPrimary : tk.textSecondary,
                        HAlign::Left,
                        VAlign::Center,
                        false);
    }
    const RectF reqActTr = mReqTabRects[actReq];
    const RectF reqBar =
            mReqIndicator.approach({reqActTr.x + 6.0f, reqActTr.y, std::max(8.0f, reqActTr.w - 12.0f), 2.0f}, 26.0f);
    canvas.fillRoundedRect(reqBar, 1.0f, tk.accent);

    if (mReqMode == ReqMode::ProtoTree) {
        canvas.drawLine({mReqDividerX, reqBarY + 6.0f}, {mReqDividerX, reqBarY + 22.0f}, tk.strokeSubtle, 1.0f);
    }

    canvas.fillRect(mSplitterRect, tk.panelSurface);
    const float spGlow = mSplitAnim.approach((mHoverSplit || mDragSplit) ? 1.0f : 0.0f, 22.0f);
    canvas.drawLine({mSplitterRect.x, mSplitterRect.centerY()},
                    {mSplitterRect.right(), mSplitterRect.centerY()},
                    Color::lerp(tk.strokeSubtle, tk.accent, spGlow),
                    1.0f + spGlow);

    const float rStripY = mSplitterRect.bottom() + 30.0f;
    canvas.fillRect({mRect.x, mSplitterRect.bottom(), mRect.w, 30.0f}, tk.panelSurface);
    canvas.fillRect({mRect.x, rStripY, mRect.w, 28.0f}, tk.headerSurface);
    canvas.drawLine({mRect.x, rStripY + 0.5f}, {mRect.right(), rStripY + 0.5f}, tk.strokeSubtle, 1.0f);
    canvas.drawLine({mRect.x, rStripY + 27.5f}, {mRect.right(), rStripY + 27.5f}, tk.strokeSubtle, 1.0f);

    const char* const respLabels[3] = {"响应结构", "响应字节", "响应文本"};
    for (int i = 0; i < 3; ++i) {
        const bool  act = (mRespTab == i);
        const RectF tr  = mRespTabRects[i];
        const float hov = mRespTabHover[i].approach((!act && mHoverRespTab == i) ? 1.0f : 0.0f, 22.0f);
        if (act) {
            canvas.fillTopRoundedRect({tr.x, tr.y, tr.w, tr.h + 1.0f}, 4.0f, tk.panelSurface);
            canvas.drawLine({tr.x, tr.y + 3.5f}, {tr.x, tr.bottom()}, tk.strokeSubtle, 1.0f);
            canvas.drawLine({tr.right(), tr.y + 3.5f}, {tr.right(), tr.bottom()}, tk.strokeSubtle, 1.0f);
        } else if (hov > 0.01f) {
            canvas.fillTopRoundedRect(tr, 4.0f, tk.subtleHover.withAlphaScale(hov));
        }
        Icons::draw(canvas, subIcons[i], {tr.x + 12.0f, tr.y, 15.0f, tr.h}, act ? tk.accent : tk.textSecondary, 1.2f);
        canvas.drawText(respLabels[i],
                        {tr.x + 34.0f, tr.y, std::max(0.0f, tr.w - 44.0f), tr.h},
                        act ? FontRole::UiMedium : FontRole::UiRegular,
                        act ? tk.textPrimary : tk.textSecondary,
                        HAlign::Left,
                        VAlign::Center,
                        false);
    }
    const RectF respActTr = mRespTabRects[mRespTab];
    const RectF respBar   = mRespIndicator.approach(
            {respActTr.x + 6.0f, respActTr.y, std::max(8.0f, respActTr.w - 12.0f), 2.0f}, 26.0f);
    canvas.fillRoundedRect(respBar, 1.0f, tk.accent);

    for (Widget* ch: mChildren) {
        if (ch && ch->isVisible())
            ch->paint(canvas);
    }
}

CursorKind ComposerView::cursorAt(const PointF pos) const {
    if (mDragSplit || mSplitterRect.adjusted(0.0f, -2.0f, 0.0f, 2.0f).contains(pos)) {
        return CursorKind::SizeNS;
    }
    for (const RectF& r: mReqTabRects) {
        if (r.contains(pos))
            return CursorKind::Hand;
    }
    for (const RectF& r: mRespTabRects) {
        if (r.contains(pos))
            return CursorKind::Hand;
    }
    return Widget::cursorAt(pos);
}

bool ComposerView::onMouseMove(const PointF pos, const std::uint8_t mods) {
    if (mDragSplit) {
        const float remainH = std::max(120.0f, mRect.h - 34.0f);
        mReqRatio           = std::clamp((pos.y - (mRect.y + 34.0f)) / remainH, 0.22f, 0.78f);
        onLayout();
        invalidate();
        return true;
    }
    const bool hs = mSplitterRect.adjusted(0.0f, -2.0f, 0.0f, 2.0f).contains(pos);
    int        hr = -1;
    int        hp = -1;
    for (int i = 0; i < 3; ++i) {
        if (mReqTabRects[i].contains(pos))
            hr = i;
        if (mRespTabRects[i].contains(pos))
            hp = i;
    }
    if (hs != mHoverSplit || hr != mHoverReqTab || hp != mHoverRespTab) {
        mHoverSplit   = hs;
        mHoverReqTab  = hr;
        mHoverRespTab = hp;
        invalidate();
    }
    return Widget::onMouseMove(pos, mods);
}

bool ComposerView::onMouseDown(const PointF pos, const MouseButton button, const std::uint8_t mods) {
    if (button == MouseButton::Left) {
        if (mSplitterRect.adjusted(0.0f, -2.0f, 0.0f, 2.0f).contains(pos)) {
            mDragSplit = true;
            if (mCtx)
                mCtx->captureMouse(this);
            invalidate();
            return true;
        }
        for (int i = 0; i < 3; ++i) {
            if (mReqTabRects[i].contains(pos)) {
                switchReqMode(static_cast<ReqMode>(i));
                return true;
            }
            if (mRespTabRects[i].contains(pos)) {
                switchRespTab(i);
                return true;
            }
        }
    }
    return Widget::onMouseDown(pos, button, mods);
}

bool ComposerView::onMouseUp(const PointF pos, const MouseButton button, const std::uint8_t mods) {
    if (mDragSplit) {
        mDragSplit = false;
        if (mCtx)
            mCtx->releaseMouse(this);
        invalidate();
        return true;
    }
    return Widget::onMouseUp(pos, button, mods);
}

void ComposerView::onMouseLeave() {
    if (mHoverSplit || mHoverReqTab != -1 || mHoverRespTab != -1) {
        mHoverSplit   = false;
        mHoverReqTab  = -1;
        mHoverRespTab = -1;
        invalidate();
    }
    Widget::onMouseLeave();
}

} // namespace PacketHelper::UI
