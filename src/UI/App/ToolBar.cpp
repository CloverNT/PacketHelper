#include "App/ToolBar.hpp"

#include <algorithm>

#include <CloverUIKit/Gfx/Theme.hpp>

namespace PacketHelper::UI {

ToolBar::ToolBar() {
    mBtnNew.setTooltip("新建请求 (Ctrl+N)");
    mBtnOpen.setTooltip("打开会话 (Ctrl+O)");
    mBtnSave.setTooltip("保存会话 (Ctrl+S)");
    mBtnPause.setTooltip("暂停或继续捕获 (Ctrl+E)");
    mBtnClear.setTooltip("清空列表 (Ctrl+L)");
    mBtnResend.setTooltip("编辑并重发 (Ctrl+R)");
    mBtnFind.setTooltip("搜索数据包 (Ctrl+F)");

    mBtnResend.setEnabled(false);

    mBtnNew.onClick = [this]() {
        if (onNewPacket)
            onNewPacket();
    };
    mBtnOpen.onClick = [this]() {
        if (onOpenSession)
            onOpenSession();
    };
    mBtnSave.onClick = [this]() {
        if (onSaveSession)
            onSaveSession();
    };
    mBtnPause.onToggled = [this](const bool paused) {
        setPaused(paused);
        if (onTogglePause)
            onTogglePause(paused);
    };
    mBtnClear.onClick = [this]() {
        if (onClearCapture)
            onClearCapture();
    };
    mBtnResend.onClick = [this]() {
        if (onEditResend)
            onEditResend();
    };
    mBtnFind.onClick = [this]() {
        if (onFocusSearch)
            onFocusSearch();
    };

    for (Widget* w: std::initializer_list<Widget*>{
                 &mBtnNew, &mBtnOpen, &mBtnSave, &mBtnPause, &mBtnClear, &mBtnResend, &mBtnFind}) {
        addChild(w);
    }
}

void ToolBar::setPaused(const bool paused) {
    mBtnPause.setChecked(paused);
    mBtnPause.setIcon(paused ? IconId::ResumeCapture : IconId::PauseCapture);
    mBtnPause.setLabel(paused ? "继续捕获" : "暂停捕获");
    invalidate();
}

void ToolBar::setHasSelection(const bool hasSel) {
    mBtnResend.setEnabled(hasSel);
}

void ToolBar::setSchemaStatus(std::string status) {
    mSchemaStatus = std::move(status);
    onLayout();
    invalidate();
}

void ToolBar::onLayout() {
    const float y = mRect.y + (mRect.h - 24.0f) * 0.5f;
    float       x = mRect.x + Metrics::kOuterMargin + 2.0f;

    mBtnNew.setRect({x, y, 28.0f, 24.0f});
    x += 30.0f;
    mBtnOpen.setRect({x, y, 28.0f, 24.0f});
    x += 30.0f;
    mBtnSave.setRect({x, y, 28.0f, 24.0f});
    x += 34.0f;

    mDiv1X = x;
    x += 8.0f;

    mBtnPause.setRect({x, y, 92.0f, 24.0f});
    x += 96.0f;
    mBtnClear.setRect({x, y, 66.0f, 24.0f});
    x += 72.0f;

    mDiv2X = x;
    x += 8.0f;

    mBtnResend.setRect({x, y, 106.0f, 24.0f});
    x += 110.0f;
    mBtnFind.setRect({x, y, 28.0f, 24.0f});
    x += 32.0f;

    const float textW = mCtx ? mCtx->measureText(mSchemaStatus, FontRole::UiSmall).w
                             : static_cast<float>(mSchemaStatus.size()) * 4.8f;
    const float sw    = std::clamp(std::ceil(textW) + 40.0f, 118.0f, 280.0f);
    const float sx    = mRect.right() - Metrics::kOuterMargin - sw;
    if (sx > x + 12.0f) {
        mSchemaRect = {sx, y + 1.0f, sw, 22.0f};
    } else {
        mSchemaRect = {};
    }
}

void ToolBar::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();

    canvas.fillRect(mRect, tk.shellCanvas);

    for (Widget* ch: mChildren) {
        if (ch && ch->isVisible())
            ch->paint(canvas);
    }

    canvas.drawLine({mDiv1X, mRect.y + 8.0f}, {mDiv1X, mRect.bottom() - 8.0f}, tk.strokeSubtle, 1.0f);
    canvas.drawLine({mDiv2X, mRect.y + 8.0f}, {mDiv2X, mRect.bottom() - 8.0f}, tk.strokeSubtle, 1.0f);

    if (!mSchemaRect.empty()) {
        const float hov = mSchemaHoverAnim.approach(mHoverSchema ? 1.0f : 0.0f, 22.0f);
        canvas.fillRoundedRect(mSchemaRect, 4.0f, Color::lerp(tk.panelSurface, tk.subtleHover, hov));
        canvas.strokeRoundedRect(mSchemaRect, 4.0f, Color::lerp(tk.strokeSubtle, tk.accent.withAlpha(120), hov), 1.0f);
        Icons::draw(canvas,
                    IconId::Structure,
                    {mSchemaRect.x + 8.0f, mSchemaRect.y, 15.0f, mSchemaRect.h},
                    tk.accent,
                    1.2f);
        canvas.drawText(mSchemaStatus,
                        {mSchemaRect.x + 29.0f, mSchemaRect.y, mSchemaRect.w - 36.0f, mSchemaRect.h},
                        FontRole::UiSmall,
                        tk.textSecondary,
                        HAlign::Left,
                        VAlign::Center,
                        true);
    }
}

CursorKind ToolBar::cursorAt(const PointF pos) const {
    if (!mSchemaRect.empty() && mSchemaRect.contains(pos))
        return CursorKind::Hand;
    return Widget::cursorAt(pos);
}

bool ToolBar::onMouseMove(const PointF pos, const std::uint8_t mods) {
    const bool hs = !mSchemaRect.empty() && mSchemaRect.contains(pos);
    if (hs != mHoverSchema) {
        mHoverSchema = hs;
        invalidate();
    }
    return Widget::onMouseMove(pos, mods);
}

bool ToolBar::onMouseDown(const PointF pos, const MouseButton button, const std::uint8_t mods) {
    if (button == MouseButton::Left && !mSchemaRect.empty() && mSchemaRect.contains(pos)) {
        if (onSchemaBadgeClicked && mCtx && mCtx->window()) {
            onSchemaBadgeClicked(mCtx->window()->clientToScreen({mSchemaRect.x, mSchemaRect.bottom() + 2.0f}));
        }
        return true;
    }
    return Widget::onMouseDown(pos, button, mods);
}

void ToolBar::onMouseLeave() {
    mHoverSchema = false;
    Widget::onMouseLeave();
}

} // namespace PacketHelper::UI
