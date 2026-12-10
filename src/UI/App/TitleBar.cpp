#include "App/TitleBar.hpp"

#include <algorithm>
#include <cmath>

#include <CloverUIKit/Gfx/Icons.hpp>
#include <CloverUIKit/Gfx/Theme.hpp>

namespace PacketHelper::UI {

TitleBar::TitleBar() {
    mMenus[0].label    = "文件(F)";
    mMenus[0].mnemonic = 'F';
    mMenus[1].label    = "编辑(E)";
    mMenus[1].mnemonic = 'E';
    mMenus[2].label    = "视图(V)";
    mMenus[2].mnemonic = 'V';
    mMenus[3].label    = "捕获(C)";
    mMenus[3].mnemonic = 'C';
    mMenus[4].label    = "工具(T)";
    mMenus[4].mnemonic = 'T';
    mMenus[5].label    = "窗口(W)";
    mMenus[5].mnemonic = 'W';
    mMenus[6].label    = "帮助(H)";
    mMenus[6].mnemonic = 'H';
}

void TitleBar::setPaused(const bool paused) {
    if (mPaused != paused) {
        mPaused = paused;
        invalidate();
    }
}

void TitleBar::setCustomChromeMode(const bool customChrome) {
    if (mCustomChrome != customChrome) {
        mCustomChrome = customChrome;
        invalidate();
    }
}

void TitleBar::onLayout() {
    updateMenuRects(nullptr);
}

void TitleBar::updateMenuRects(Canvas* const canvasOrNull) {
    float       x    = mRect.x + (mCustomChrome ? 34.0f : 6.0f);
    const float btnH = 24.0f;
    const float btnY = mRect.y + (mRect.h - btnH) * 0.5f;

    const auto measure = [&](const std::string_view s, const FontRole role) -> float {
        if (canvasOrNull)
            return canvasOrNull->measureText(s, role).w;
        if (mCtx)
            return mCtx->measureText(s, role).w;
        return static_cast<float>(s.size()) * 5.6f;
    };

    for (auto& m: mMenus) {
        const float textW = measure(m.label, FontRole::UiRegular);
        const float w     = std::ceil(textW) + 18.0f;
        m.rect            = {x, btnY, w, btnH};
        x += w + 4.0f;
    }

    if (mCustomChrome) {
        const float cw = Metrics::kCaptionBtnWidth;
        mCloseRect     = {mRect.right() - cw, mRect.y, cw, mRect.h};
        mMaxRect       = {mCloseRect.x - cw, mRect.y, cw, mRect.h};
        mMinRect       = {mMaxRect.x - cw, mRect.y, cw, mRect.h};

        const std::string badgeTxt = mPaused ? "PacketHelper · 已暂停" : "PacketHelper";
        const float       bw       = std::ceil(measure(badgeTxt, FontRole::UiSmall)) + 34.0f;
        const float       bx       = mMinRect.x - bw - 10.0f;
        if (bx > x + 24.0f) {
            mBadgeRect = {bx, mRect.y + (mRect.h - 22.0f) * 0.5f, bw, 22.0f};
        } else {
            mBadgeRect = {};
        }
    } else {
        mMinRect = mMaxRect = mCloseRect = mBadgeRect = {};
    }
}

CaptionHit TitleBar::hitTestCaption(const PointF pos) const noexcept {
    if (!mCustomChrome || !mRect.contains(pos)) {
        return CaptionHit::Client;
    }
    if (pos.x < mRect.x + 32.0f) {
        return CaptionHit::SystemMenu;
    }
    for (const auto& m: mMenus) {
        if (m.rect.contains(pos))
            return CaptionHit::Client;
    }
    if (mMinRect.contains(pos))
        return CaptionHit::MinimizeButton;
    if (mMaxRect.contains(pos))
        return CaptionHit::MaximizeButton;
    if (mCloseRect.contains(pos))
        return CaptionHit::CloseButton;
    return CaptionHit::DragCaption;
}

bool TitleBar::openMenuByMnemonic(const char upperChar) {
    for (int i = 0; i < static_cast<int>(mMenus.size()); ++i) {
        if (mMenus[i].mnemonic == upperChar) {
            openTopMenu(i);
            return true;
        }
    }
    return false;
}

void TitleBar::openTopMenu(const int index) {
    if (index < 0 || index >= static_cast<int>(mMenus.size()) || !onBuildMenu || !mCtx || !mCtx->window()) {
        return;
    }
    auto items = onBuildMenu(index);
    if (items.empty())
        return;

    mOpenMenu = index;
    invalidate();
    const RectF  mr  = mMenus[index].rect;
    const PointF scr = mCtx->window()->clientToScreen({mr.x, mr.bottom() + 2.0f});
    mPopup.showAtScreen(mCtx->window(), scr, std::move(items), [this, index]() {
        if (mOpenMenu == index) {
            mLastClosedMenu = index;
            mLastClosedAt   = AnimClock::now();
            mOpenMenu       = -1;
        }
        invalidate();
    });
}

void TitleBar::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk     = theme();
    const bool  active = !mCtx || mCtx->windowActive();

    updateMenuRects(&canvas);
    canvas.fillRect(mRect, tk.shellCanvas);

    if (mCustomChrome) {
        Icons::draw(canvas,
                    IconId::AppLogo,
                    {mRect.x + 10.0f, mRect.y + (mRect.h - 16.0f) * 0.5f, 16.0f, 16.0f},
                    tk.accent,
                    1.3f);
    }

    const float openA = mOpenPillAlpha.approach(mOpenMenu >= 0 ? 1.0f : 0.0f, 24.0f);
    if (mOpenMenu >= 0 && mOpenMenu < static_cast<int>(mMenus.size())) {
        const RectF pill = mOpenPill.approach(mMenus[mOpenMenu].rect, 28.0f);
        canvas.fillRoundedRect(pill, Metrics::kControlRadius, tk.subtlePressed.withAlphaScale(openA));
    } else if (openA > 0.01f && mOpenPill.valid()) {
        canvas.fillRoundedRect(mOpenPill.approach(mMenus[0].rect, 28.0f),
                               Metrics::kControlRadius,
                               tk.subtlePressed.withAlphaScale(openA));
    } else {
        mOpenPill.reset();
    }

    const Color menuFg = active ? tk.textPrimary : tk.textMuted;
    for (int i = 0; i < static_cast<int>(mMenus.size()); ++i) {
        auto&       m   = mMenus[i];
        const float hov = m.hoverAnim.approach((i == mHoverMenu && i != mOpenMenu) ? 1.0f : 0.0f, 22.0f);
        if (hov > 0.005f) {
            canvas.fillRoundedRect(m.rect, Metrics::kControlRadius, tk.subtleHover.withAlphaScale(hov));
        }
        canvas.drawText(m.label, m.rect, FontRole::UiRegular, menuFg, HAlign::Center, VAlign::Center, false);
    }

    if (mCustomChrome) {
        if (!mBadgeRect.empty()) {
            const float pauseT = mPauseBadgeAnim.approach(mPaused ? 1.0f : 0.0f, 18.0f);
            canvas.fillRoundedRect(mBadgeRect, 11.0f, tk.controlFill);
            canvas.strokeRoundedRect(
                    mBadgeRect, 11.0f, Color::lerp(tk.strokeSubtle, tk.semanticWarning.withAlpha(110), pauseT), 1.0f);
            const Color dotCol = Color::lerp(tk.semanticSuccess, tk.semanticWarning, pauseT);
            canvas.fillCircle({mBadgeRect.x + 12.0f, mBadgeRect.centerY()}, 3.2f, dotCol);
            const std::string badgeTxt = mPaused ? "PacketHelper · 已暂停" : "PacketHelper";
            canvas.drawText(badgeTxt,
                            {mBadgeRect.x + 22.0f, mBadgeRect.y, mBadgeRect.w - 30.0f, mBadgeRect.h},
                            FontRole::UiSmall,
                            active ? tk.textSecondary : tk.textMuted,
                            HAlign::Left,
                            VAlign::Center,
                            true);
        }

        const Color capFg = active ? tk.textPrimary : tk.textMuted;

        const float minA = mMinAnim.approach(mHoverCapBtn == 1 ? 1.0f : 0.0f, 22.0f);
        if (minA > 0.005f) {
            const Color c = (mPressCapBtn == 1) ? tk.subtlePressed : tk.subtleHover;
            canvas.fillRect(mMinRect, c.withAlphaScale(minA));
        }
        canvas.drawLine({mMinRect.centerX() - 5.0f, mMinRect.centerY()},
                        {mMinRect.centerX() + 5.0f, mMinRect.centerY()},
                        capFg,
                        1.0f);

        const float maxA = mMaxAnim.approach(mHoverCapBtn == 2 ? 1.0f : 0.0f, 22.0f);
        if (maxA > 0.005f) {
            const Color c = (mPressCapBtn == 2) ? tk.subtlePressed : tk.subtleHover;
            canvas.fillRect(mMaxRect, c.withAlphaScale(maxA));
        }
        const bool isMax = mCtx && mCtx->window() && mCtx->window()->isMaximized();
        if (!isMax) {
            canvas.strokeRect({mMaxRect.centerX() - 5.0f, mMaxRect.centerY() - 5.0f, 10.0f, 10.0f}, capFg, 1.0f);
        } else {
            const float cx = mMaxRect.centerX();
            const float cy = mMaxRect.centerY();
            canvas.strokeRect({cx - 5.0f, cy - 3.0f, 8.0f, 8.0f}, capFg, 1.0f);
            canvas.drawPolyline(std::array<PointF, 4>{{{cx - 3.0f, cy - 3.0f},
                                                       {cx - 3.0f, cy - 5.0f},
                                                       {cx + 5.0f, cy - 5.0f},
                                                       {cx + 5.0f, cy + 3.0f}}},
                                capFg,
                                1.0f,
                                false);
            canvas.drawLine({cx + 3.0f, cy + 3.0f}, {cx + 5.0f, cy + 3.0f}, capFg, 1.0f);
        }

        const float clsA = mCloseAnim.approach(mHoverCapBtn == 3 ? 1.0f : 0.0f, 24.0f);
        if (clsA > 0.005f) {
            const Color c = (mPressCapBtn == 3) ? tk.closePressedBg : tk.closeHoverBg;
            canvas.fillRect(mCloseRect, c.withAlphaScale(clsA));
        }
        const Color closeFg = Color::lerp(capFg, Color{255, 255, 255, 255}, clsA);
        const float ccx     = mCloseRect.centerX();
        const float ccy     = mCloseRect.centerY();
        canvas.drawLine({ccx - 4.5f, ccy - 4.5f}, {ccx + 4.5f, ccy + 4.5f}, closeFg, 1.15f);
        canvas.drawLine({ccx + 4.5f, ccy - 4.5f}, {ccx - 4.5f, ccy + 4.5f}, closeFg, 1.15f);
    }

    canvas.drawLine({mRect.x, mRect.bottom() - 0.5f}, {mRect.right(), mRect.bottom() - 0.5f}, tk.strokeSubtle, 1.0f);
}

CursorKind TitleBar::cursorAt(PointF) const {
    return CursorKind::Arrow;
}

bool TitleBar::onMouseMove(const PointF pos, std::uint8_t) {
    int hm = -1;
    for (int i = 0; i < static_cast<int>(mMenus.size()); ++i) {
        if (mMenus[i].rect.contains(pos)) {
            hm = i;
            break;
        }
    }
    int hc = 0;
    if (mCustomChrome) {
        if (mMinRect.contains(pos))
            hc = 1;
        else if (mMaxRect.contains(pos))
            hc = 2;
        else if (mCloseRect.contains(pos))
            hc = 3;
    }

    if (hm != mHoverMenu || hc != mHoverCapBtn) {
        mHoverMenu   = hm;
        mHoverCapBtn = hc;
        if (mPopup.isOpen() && hm >= 0 && hm != mOpenMenu) {
            openTopMenu(hm);
        } else {
            invalidate();
        }
    }
    return true;
}

bool TitleBar::onMouseDown(const PointF pos, const MouseButton button, std::uint8_t) {
    if (button != MouseButton::Left)
        return false;
    for (int i = 0; i < static_cast<int>(mMenus.size()); ++i) {
        if (mMenus[i].rect.contains(pos)) {
            if (i == mLastClosedMenu && (AnimClock::now() - mLastClosedAt) < 0.08) {
                mLastClosedMenu = -1;
                return true;
            }
            if (mOpenMenu == i && mPopup.isOpen()) {
                mPopup.close();
            } else {
                openTopMenu(i);
            }
            return true;
        }
    }

    if (mCustomChrome) {
        if (mMinRect.contains(pos)) {
            mPressCapBtn = 1;
            if (mCtx)
                mCtx->captureMouse(this);
            invalidate();
            return true;
        }
        if (mMaxRect.contains(pos)) {
            mPressCapBtn = 2;
            if (mCtx)
                mCtx->captureMouse(this);
            invalidate();
            return true;
        }
        if (mCloseRect.contains(pos)) {
            mPressCapBtn = 3;
            if (mCtx)
                mCtx->captureMouse(this);
            invalidate();
            return true;
        }
    }
    return false;
}

bool TitleBar::onMouseUp(const PointF pos, const MouseButton button, std::uint8_t) {
    if (mCtx)
        mCtx->releaseMouse(this);
    if (button == MouseButton::Left && mPressCapBtn != 0) {
        const int pressed = mPressCapBtn;
        mPressCapBtn      = 0;
        invalidate();
        if (pressed == 1 && mMinRect.contains(pos)) {
            mHoverCapBtn = 0;
            if (onMinimize)
                onMinimize();
        } else if (pressed == 2 && mMaxRect.contains(pos)) {
            mHoverCapBtn = 0;
            if (onToggleMaximize)
                onToggleMaximize();
        } else if (pressed == 3 && mCloseRect.contains(pos)) {
            mHoverCapBtn = 0;
            if (onClose)
                onClose();
        }
        return true;
    }
    return false;
}

void TitleBar::onMouseLeave() {
    if (mHoverMenu != -1 || mHoverCapBtn != 0 || mPressCapBtn != 0) {
        mHoverMenu   = -1;
        mHoverCapBtn = 0;
        mPressCapBtn = 0;
        invalidate();
    }
}

} // namespace PacketHelper::UI
