#include "App/CaptureView.hpp"

#include <algorithm>
#include <charconv>
#include <utility>

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Utf.hpp>

namespace PacketHelper::UI {

CaptureView::CaptureView() {
    mDirCombo.setItems({"全部方向", "↑ 仅发送", "↓ 仅接收"});
    mDirCombo.setCurrentIndex(0, false);
    mDirCombo.onChanged = [this](const int idx) { setDirectionFilter(idx); };

    mChanCombo.setItems({"全部通道", "仅 SSO", "仅 o3"});
    mChanCombo.setCurrentIndex(0, false);
    mChanCombo.onChanged = [this](const int idx) { setChannelFilter(idx); };

    mBtnFollow.setChecked(true);
    mBtnFollow.setTooltip("收到新数据包时自动滚动到底部");
    mBtnFollow.onToggled = [this](const bool follow) {
        if (follow)
            mTable.scrollToBottom();
    };

    mBtnSearchBody.setChecked(false);
    mBtnSearchBody.setTooltip("同时在载荷文本或十六进制字节中搜索");
    mBtnSearchBody.onToggled = [this](bool) { refreshAfterFilterChange(); };

    mSearchEdit.setLeadingIcon(IconId::Search);
    mSearchEdit.setClearButtonEnabled(true);
    mSearchEdit.setPlaceholder("筛选命令 (Ctrl+F)...");
    mSearchEdit.onTextChanged = [this](const std::string&) { refreshAfterFilterChange(); };

    mTable.setEmptyText("等待捕获数据包，或通过“文件 -> 打开会话”导入会话文件");
    mTable.setColumns({
            {ColIdNum, "序号", 54.0f, 54.0f, 44.0f, true, false, false, HAlign::Right, FontRole::Mono},
            {ColTime, "时间", 106.0f, 106.0f, 84.0f, true, false, true, HAlign::Left, FontRole::Mono},
            {ColDir, "方向", 66.0f, 66.0f, 54.0f, true, false, true, HAlign::Center, FontRole::UiMedium},
            {ColChan, "通道", 50.0f, 50.0f, 42.0f, true, false, true, HAlign::Center, FontRole::MonoSmall},
            {ColSeq, "Seq", 68.0f, 68.0f, 52.0f, true, false, true, HAlign::Right, FontRole::Mono},
            {ColCommand, "命令", 260.0f, 260.0f, 120.0f, true, true, false, HAlign::Left, FontRole::Mono},
            {ColUin, "账号 (UIN)", 98.0f, 98.0f, 68.0f, true, false, true, HAlign::Left, FontRole::Mono},
            {ColEnc, "加密", 56.0f, 56.0f, 46.0f, true, false, true, HAlign::Center, FontRole::MonoSmall},
            {ColLen, "长度", 68.0f, 68.0f, 52.0f, true, false, true, HAlign::Right, FontRole::Mono},
    });

    mTable.onQueryCellFast = [this](const int r, const int c, TableView::FastCell& out) { queryCellFast(r, c, out); };
    mTable.onSelectionChanged = [this](const int row) {
        const PacketRecord* rec = mBuffer.shownAt(row);
        mSelectedCaptureId      = rec ? rec->captureId : 0;
        if (row >= 0 && row + 2 < mBuffer.shownCount()) {
            mBtnFollow.setChecked(false);
        }
        if (onPacketSelected)
            onPacketSelected(rec);
    };
    mTable.onRowActivated = [this](const int row, int) {
        if (const PacketRecord* rec = mBuffer.shownAt(row); rec && onEditAndResend) {
            onEditAndResend(*rec);
        }
    };
    mTable.onContextMenu = [this](const int row, const PointF scr) { showRowMenu(row, scr); };

    for (Widget* w:
         std::initializer_list<Widget*>{&mDirCombo, &mChanCombo, &mBtnFollow, &mBtnSearchBody, &mSearchEdit, &mTable}) {
        addChild(w);
    }
}

void CaptureView::appendPackets(std::vector<PacketRecord>& batch) {
    if (batch.empty())
        return;
    const bool hadSelection = (mSelectedCaptureId != 0);
    (void) mBuffer.appendBatch(batch);

    mTable.setRowCount(mBuffer.shownCount());
    if (hadSelection) {
        const int newRow = mBuffer.findShownRowByCaptureId(mSelectedCaptureId);
        mTable.setSelectedRow(newRow, false, false);
        if (newRow < 0) {
            mSelectedCaptureId = 0;
            if (onPacketSelected)
                onPacketSelected(nullptr);
        }
    }
    if (mBtnFollow.isChecked()) {
        mTable.scrollToBottom();
    }
    if (onCountsChanged)
        onCountsChanged();
}

void CaptureView::replaceAllPackets(std::vector<PacketRecord> records) {
    mBuffer.clear();
    mSelectedCaptureId = 0;
    if (!records.empty()) {
        (void) mBuffer.appendBatch(records);
    }
    mTable.setRowCount(mBuffer.shownCount());
    if (mBuffer.shownCount() > 0) {
        mTable.setSelectedRow(0, true, true);
    } else if (onPacketSelected) {
        onPacketSelected(nullptr);
    }
    if (onCountsChanged)
        onCountsChanged();
}

void CaptureView::clearAll() {
    mBuffer.clear();
    mSelectedCaptureId = 0;
    mTable.setRowCount(0);
    mTable.setSelectedRow(-1, false, false);
    if (onPacketSelected)
        onPacketSelected(nullptr);
    if (onCountsChanged)
        onCountsChanged();
}

const PacketRecord* CaptureView::selectedPacket() const noexcept {
    return mBuffer.shownAt(mTable.selectedRow());
}

void CaptureView::setDirectionFilter(const int dir) {
    mDirFilter = std::clamp(dir, 0, 2);
    mDirCombo.setCurrentIndex(mDirFilter, false);
    mBuffer.setDirectionFilter(mDirFilter);
    refreshAfterFilterChange();
}

void CaptureView::setChannelFilter(const int chan) {
    mChanFilter = std::clamp(chan, 0, 2);
    mChanCombo.setCurrentIndex(mChanFilter, false);
    mBuffer.setChannelFilter(mChanFilter);
    refreshAfterFilterChange();
}

void CaptureView::setFollowTail(const bool follow) {
    mBtnFollow.setChecked(follow);
    if (follow)
        mTable.scrollToBottom();
}

void CaptureView::focusSearchBox() {
    mSearchEdit.focus();
    mSearchEdit.selectAll();
}

void CaptureView::refreshAfterFilterChange() {
    mBuffer.setSearch(mSearchEdit.text(), mBtnSearchBody.isChecked());
    mTable.setRowCount(mBuffer.shownCount());
    if (mSelectedCaptureId != 0) {
        const int r = mBuffer.findShownRowByCaptureId(mSelectedCaptureId);
        mTable.setSelectedRow(r, false, r >= 0);
    }
    if (onCountsChanged)
        onCountsChanged();
    invalidate();
}

void CaptureView::saveSettings(Util::Settings& s) const {
    s.setString("capture.columns", mTable.saveColumnState());
    s.setBool("capture.followTail", mBtnFollow.isChecked());
}

void CaptureView::restoreSettings(const Util::Settings& s) {
    mTable.restoreColumnState(s.getString("capture.columns"));
    mBtnFollow.setChecked(s.getBool("capture.followTail", true));
}

void CaptureView::queryCellFast(const int row, const int colId, TableView::FastCell& out) const noexcept {
    const PacketRecord* rec = mBuffer.shownAt(row);
    if (!rec)
        return;
    const auto& tk = theme();

    switch (colId) {
    case ColIdNum: {
        auto [ptr, ec] = std::to_chars(out.inlineBuf, out.inlineBuf + sizeof(out.inlineBuf) - 1, rec->captureId);
        (void) ec;
        out.text = std::string_view(out.inlineBuf, static_cast<std::size_t>(ptr - out.inlineBuf));
        out.fg   = tk.textMuted;
        break;
    }
    case ColTime:
        out.text = rec->shortTimeView();
        out.fg   = tk.textSecondary;
        break;
    case ColDir:
        out.text = rec->directionText();
        out.fg   = rec->isSend() ? tk.semanticSend : tk.semanticRecv;
        break;
    case ColChan:
        out.text = rec->channelText();
        out.fg   = rec->isO3() ? tk.accent : tk.textSecondary;
        break;
    case ColSeq:
        if (rec->isO3()) {
            out.text = "—";
            out.fg   = tk.textMuted;
        } else {
            auto [ptr, ec] = std::to_chars(out.inlineBuf, out.inlineBuf + sizeof(out.inlineBuf) - 1, rec->seq);
            (void) ec;
            out.text = std::string_view(out.inlineBuf, static_cast<std::size_t>(ptr - out.inlineBuf));
            out.fg   = tk.textSecondary;
        }
        break;
    case ColCommand:
        out.text = rec->command;
        out.fg   = tk.textPrimary;
        break;
    case ColUin:
        out.text = rec->uin.empty() ? std::string_view("—") : std::string_view(rec->uin);
        out.fg   = rec->uin.empty() ? tk.textMuted : tk.textSecondary;
        break;
    case ColEnc:
        out.text = rec->encText();
        out.fg   = tk.textMuted;
        break;
    case ColLen: {
        auto [ptr, ec] = std::to_chars(out.inlineBuf, out.inlineBuf + sizeof(out.inlineBuf) - 4, rec->body.size());
        (void) ec;
        *ptr++   = ' ';
        *ptr++   = 'B';
        out.text = std::string_view(out.inlineBuf, static_cast<std::size_t>(ptr - out.inlineBuf));
        out.fg   = rec->body.empty() ? tk.textMuted : tk.textSecondary;
        break;
    }
    }
}

void CaptureView::showRowMenu(const int row, const PointF screenPt) {
    if (!mCtx || !mCtx->window())
        return;
    const PacketRecord* rec = mBuffer.shownAt(row);

    std::vector<MenuItem> items;
    if (rec != nullptr) {
        const PacketRecord copyRec = *rec;
        items.push_back(MenuItem::makeAction(
                "编辑并重发(&R)",
                [this, copyRec]() {
                    if (onEditAndResend)
                        onEditAndResend(copyRec);
                },
                "Ctrl+R",
                IconId::EditResend));

        items.push_back(MenuItem::makeAction(
                "按此命令新建规则(&M)",
                [this, copyRec]() {
                    if (onCreateRuleFromPacket)
                        onCreateRuleFromPacket(copyRec.command, copyRec.kind);
                },
                {},
                IconId::Rules));

        items.push_back(MenuItem::makeSeparator());
        items.push_back(MenuItem::makeAction(
                "复制命令(&C)",
                [this, copyRec]() { Pal::setClipboardText(copyRec.command, mCtx->window()); },
                "Ctrl+C",
                IconId::Copy));

        items.push_back(MenuItem::makeAction(
                "复制载荷十六进制(&H)",
                [this, copyRec]() { Pal::setClipboardText(Util::toHex(copyRec.body, true), mCtx->window()); },
                {},
                IconId::HexBytes,
                !copyRec.body.empty()));

        items.push_back(MenuItem::makeAction(
                "复制整行摘要(&L)",
                [this, copyRec]() {
                    const std::string line =
                            "#" + std::to_string(copyRec.captureId) + "\t" + Util::formatFullTime(copyRec.tsUnixNanos) +
                            "\t" + std::string(copyRec.directionText()) + "\t" + std::string(copyRec.channelText()) +
                            "\t" + copyRec.command + "\t" + std::to_string(copyRec.body.size()) + "B";
                    Pal::setClipboardText(line, mCtx->window());
                },
                {},
                IconId::TextDoc));
        items.push_back(MenuItem::makeSeparator());
    }
    items.push_back(MenuItem::makeAction(
            "清空列表(&X)", [this]() { clearAll(); }, "Ctrl+L", IconId::ClearList, mBuffer.totalCount() > 0));
    mMenu.showAtScreen(mCtx->window(), screenPt, std::move(items));
}

void CaptureView::onLayout() {
    constexpr float kFilterBarH = 32.0f;
    const float     y           = mRect.y + 4.0f;

    mDirCombo.setRect({mRect.x + 6.0f, y, 96.0f, 24.0f});
    mChanCombo.setRect({mRect.x + 106.0f, y, 88.0f, 24.0f});
    mBtnFollow.setRect({mRect.x + 206.0f, y, 96.0f, 24.0f});

    const float searchW = std::clamp(mRect.w * 0.30f, 160.0f, 256.0f);
    const float searchX = std::max(mBtnFollow.rect().right() + 108.0f, mRect.right() - searchW - 6.0f);
    mSearchEdit.setRect({searchX, y, std::max(80.0f, mRect.right() - searchX - 6.0f), 24.0f});
    mBtnSearchBody.setRect({searchX - 100.0f, y, 96.0f, 24.0f});

    mTable.setRect({mRect.x, mRect.y + kFilterBarH, mRect.w, std::max(0.0f, mRect.h - kFilterBarH)});
}

void CaptureView::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();

    canvas.fillRect({mRect.x, mRect.y, mRect.w, 32.0f}, tk.panelSurface);
    canvas.drawLine({mRect.x + 199.0f, mRect.y + 8.0f}, {mRect.x + 199.0f, mRect.y + 24.0f}, tk.strokeSubtle, 1.0f);
    canvas.drawLine({mRect.x, mRect.y + 31.5f}, {mRect.right(), mRect.y + 31.5f}, tk.strokeSubtle, 1.0f);

    for (Widget* ch: mChildren) {
        if (ch && ch->isVisible())
            ch->paint(canvas);
    }
}

bool CaptureView::onKeyDown(const Key key, const std::uint8_t mods) {
    if ((mods & ModCtrl) != 0 && key == Key::C) {
        if (const PacketRecord* rec = selectedPacket(); rec && mCtx) {
            Pal::setClipboardText(rec->command, mCtx->window());
            return true;
        }
    }
    return mTable.onKeyDown(key, mods);
}

} // namespace PacketHelper::UI
