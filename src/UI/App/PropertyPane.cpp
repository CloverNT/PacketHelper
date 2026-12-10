#include "App/PropertyPane.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Utf.hpp>

#include "Data/SchemaStore.hpp"

namespace PacketHelper::UI {

PropertyPane::PropertyPane() {
    mBtnCat.setChecked(true);
    mBtnCat.setTooltip("按分类排序");
    mBtnAlpha.setTooltip("按名称排序");

    mBtnCat.onClick = [this]() {
        mCategorized = true;
        mBtnCat.setChecked(true);
        mBtnAlpha.setChecked(false);
        rebuildGrid();
    };
    mBtnAlpha.onClick = [this]() {
        mCategorized = false;
        mBtnCat.setChecked(false);
        mBtnAlpha.setChecked(true);
        rebuildGrid();
    };

    mFilterEdit.setLeadingIcon(IconId::Search);
    mFilterEdit.setClearButtonEnabled(true);
    mFilterEdit.setPlaceholder("筛选属性...");
    mFilterEdit.onTextChanged = [this](const std::string&) { rebuildGrid(); };

    mGrid.setColumns(
            {
                    {"属性", 118.0f, 72.0f, false, FontRole::UiRegular},
                    {"值", 180.0f, 80.0f, true, FontRole::Mono},
            },
            false);
    mGrid.setShowGridLines(true);
    mGrid.setEmptyText("未选择数据包");

    mGrid.onSelectionChanged = [this](int, void* const ptr) {
        const auto raw = reinterpret_cast<std::intptr_t>(ptr);
        if (raw >= 100 && raw < 100 + static_cast<std::intptr_t>(mProps.size())) {
            mSelectedPropIdx = static_cast<int>(raw - 100);
        } else {
            mSelectedPropIdx = -1;
        }
        invalidate();
    };
    mGrid.onToggleExpand = [this](int, void* const ptr) {
        const auto raw = reinterpret_cast<std::intptr_t>(ptr);
        if (raw >= 1 && raw <= 3) {
            mCatCollapsed[raw - 1] = !mCatCollapsed[raw - 1];
            rebuildGrid();
        }
    };
    mGrid.onContextMenu = [this](const int rowIdx, void*, const PointF screenPt) { showContextMenu(rowIdx, screenPt); };

    addChild(&mBtnCat);
    addChild(&mBtnAlpha);
    addChild(&mFilterEdit);
    addChild(&mGrid);
}

void PropertyPane::inspectPacket(const PacketRecord* const rec) {
    mProps.clear();
    mSelectedPropIdx = -1;
    if (!rec) {
        rebuildGrid();
        return;
    }

    const CmdEntry* ce         = SchemaStore::instance().findCmd(rec->command);
    std::string     schemaDesc = "无匹配定义";
    if (ce) {
        const std::string& msg = rec->isSend() ? ce->req : ce->resp;
        if (!msg.empty()) {
            schemaDesc = ce->oidb ? ("Oidb -> " + msg) : msg;
        } else if (ce->oidb) {
            schemaDesc = "Oidb";
        }
    }

    mProps = {
            {"基本信息", "序号", "#" + std::to_string(rec->captureId), "按捕获先后递增的唯一编号"},
            {"基本信息", "命令", rec->command, "SSO 或 o3 通道的命令名称"},
            {"基本信息", "通道", std::string(rec->channelText()), "传输通道类型（SSO 或 o3）"},
            {"基本信息", "方向", std::string(rec->directionText()), "发送或接收方向"},

            {"会话与加密",
             "序列号 (Seq)",
             rec->isO3() ? "— (o3)" : std::to_string(rec->seq),
             "SSO 请求与响应匹配序列号"},
            {"会话与加密", "账号 (UIN)", rec->uin.empty() ? "—" : rec->uin, "当前数据包关联的登录账号"},
            {"会话与加密", "加密方式", std::string(rec->encText()), "SSO 包体加密类型（d2key / zero / none）"},

            {"时间与载荷", "捕获时间", Util::formatFullTime(rec->tsUnixNanos), "捕获该数据包时的本地时间"},
            {"时间与载荷", "载荷长度", std::to_string(rec->body.size()) + " 字节", "解密后的二进制载荷字节数"},
            {"时间与载荷", "协议映射", schemaDesc, "当前命令关联的 Protobuf 消息类型"},
    };
    mSelectedPropIdx = 1;
    rebuildGrid();
}

void PropertyPane::rebuildGrid() {
    std::vector<TreeView::FlatRow> rows;
    if (mProps.empty()) {
        mGrid.setRows(std::move(rows));
        invalidate();
        return;
    }

    const std::string q         = Util::trim(mFilterEdit.text());
    const auto        matchProp = [&](const PropEntry& p) {
        return q.empty() || Util::containsInsensitive(p.name, q) || Util::containsInsensitive(p.value, q);
    };

    if (mCategorized) {
        const char* const cats[3] = {"基本信息", "会话与加密", "时间与载荷"};
        for (int c = 0; c < 3; ++c) {
            std::vector<int> indices;
            for (int i = 0; i < static_cast<int>(mProps.size()); ++i) {
                if (mProps[i].category == cats[c] && matchProp(mProps[i])) {
                    indices.push_back(i);
                }
            }
            if (indices.empty())
                continue;

            TreeView::FlatRow catRow;
            catRow.userPtr    = reinterpret_cast<void*>(static_cast<std::intptr_t>(c + 1));
            catRow.isCategory = true;
            catRow.expanded   = !mCatCollapsed[c];
            catRow.col0       = cats[c];
            rows.push_back(std::move(catRow));

            if (!mCatCollapsed[c]) {
                for (const int idx: indices) {
                    TreeView::FlatRow r;
                    r.userPtr   = reinterpret_cast<void*>(static_cast<std::intptr_t>(100 + idx));
                    r.col0      = mProps[idx].name;
                    r.col1      = mProps[idx].value;
                    r.col0Color = theme().textSecondary;
                    rows.push_back(std::move(r));
                }
            }
        }
    } else {
        std::vector<int> indices;
        for (int i = 0; i < static_cast<int>(mProps.size()); ++i) {
            if (matchProp(mProps[i]))
                indices.push_back(i);
        }
        std::ranges::sort(indices, [this](const int a, const int b) { return mProps[a].name < mProps[b].name; });
        for (const int idx: indices) {
            TreeView::FlatRow r;
            r.userPtr   = reinterpret_cast<void*>(static_cast<std::intptr_t>(100 + idx));
            r.col0      = mProps[idx].name;
            r.col1      = mProps[idx].value;
            r.col0Color = theme().textSecondary;
            rows.push_back(std::move(r));
        }
    }

    mGrid.setRows(std::move(rows));
    if (mSelectedPropIdx >= 0) {
        mGrid.selectByUserPtr(reinterpret_cast<void*>(static_cast<std::intptr_t>(100 + mSelectedPropIdx)), false);
    }
    invalidate();
}

void PropertyPane::onLayout() {
    constexpr float kSubBarH = 30.0f;
    constexpr float kDescH   = 46.0f;

    const float btnY = mRect.y + 3.0f;
    mBtnCat.setRect({mRect.x + 6.0f, btnY, 24.0f, 24.0f});
    mBtnAlpha.setRect({mRect.x + 32.0f, btnY, 24.0f, 24.0f});
    mFilterEdit.setRect({mRect.x + 64.0f, btnY, std::max(60.0f, mRect.w - 70.0f), 24.0f});

    const float gridH = std::max(40.0f, mRect.h - kSubBarH - kDescH);
    mGrid.setRect({mRect.x, mRect.y + kSubBarH, mRect.w, gridH});
}

void PropertyPane::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();

    canvas.fillRect(mRect, tk.panelSurface);

    mBtnCat.paint(canvas);
    mBtnAlpha.paint(canvas);
    canvas.drawLine({mRect.x + 59.0f, mRect.y + 7.0f}, {mRect.x + 59.0f, mRect.y + 23.0f}, tk.strokeSubtle, 1.0f);
    mFilterEdit.paint(canvas);
    canvas.drawLine({mRect.x, mRect.y + 29.5f}, {mRect.right(), mRect.y + 29.5f}, tk.strokeSubtle, 1.0f);

    mGrid.paint(canvas);

    const RectF descBox{
            mRect.x, mGrid.rect().bottom(), mRect.w, std::max(0.0f, mRect.bottom() - mGrid.rect().bottom())};
    canvas.fillRect(descBox, tk.panelSurface);
    canvas.drawLine({descBox.x, descBox.y + 0.5f}, {descBox.right(), descBox.y + 0.5f}, tk.strokeSubtle, 1.0f);

    if (mSelectedPropIdx >= 0 && mSelectedPropIdx < static_cast<int>(mProps.size())) {
        const auto& p = mProps[mSelectedPropIdx];
        canvas.drawText(p.name,
                        {descBox.x + 8.0f, descBox.y + 4.0f, descBox.w - 16.0f, 16.0f},
                        FontRole::UiMedium,
                        tk.textPrimary,
                        HAlign::Left,
                        VAlign::Center,
                        true);
        canvas.drawText(p.description,
                        {descBox.x + 8.0f, descBox.y + 22.0f, descBox.w - 16.0f, 18.0f},
                        FontRole::UiSmall,
                        tk.textSecondary,
                        HAlign::Left,
                        VAlign::Center,
                        true);
    } else {
        canvas.drawText("选择属性查看说明",
                        descBox.inset(8.0f, 0.0f),
                        FontRole::UiSmall,
                        tk.textMuted,
                        HAlign::Left,
                        VAlign::Center,
                        true);
    }
}

bool PropertyPane::onKeyDown(const Key key, const std::uint8_t mods) {
    if ((mods & ModCtrl) != 0 && key == Key::C && mSelectedPropIdx >= 0 &&
        mSelectedPropIdx < static_cast<int>(mProps.size())) {
        if (mCtx)
            Pal::setClipboardText(mProps[mSelectedPropIdx].value, mCtx->window());
        return true;
    }
    return false;
}

void PropertyPane::showContextMenu(const int rowIdx, const PointF screenPt) {
    if (!mCtx || !mCtx->window() || rowIdx < 0 || rowIdx >= static_cast<int>(mGrid.rows().size()))
        return;
    const auto raw = reinterpret_cast<std::intptr_t>(mGrid.rows()[rowIdx].userPtr);
    if (raw < 100 || raw >= 100 + static_cast<std::intptr_t>(mProps.size()))
        return;
    const PropEntry entry = mProps[raw - 100];

    std::vector<MenuItem> items;
    items.push_back(MenuItem::makeAction(
            "复制值(&V)",
            [this, entry]() { Pal::setClipboardText(entry.value, mCtx->window()); },
            "Ctrl+C",
            IconId::Copy));
    items.push_back(MenuItem::makeAction(
            "复制名称与值(&A)",
            [this, entry]() { Pal::setClipboardText(entry.name + ": " + entry.value, mCtx->window()); },
            {},
            IconId::TextDoc));
    mMenu.showAtScreen(mCtx->window(), screenPt, std::move(items));
}

} // namespace PacketHelper::UI
