#include "App/CredentialPane.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <utility>

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Json.hpp>
#include <CloverUIKit/Util/Utf.hpp>

#include "Data/OutputLog.hpp"

namespace PacketHelper::UI {

CredentialPane::CredentialPane(HostController* const host) : mHost(host) {
    mBtnRefresh.onClick  = [this]() { refreshFromHost(); };
    mBtnReveal.onToggled = [this](const bool rev) {
        mReveal = rev;
        mBtnReveal.setIcon(rev ? IconId::EyeHide : IconId::EyeShow);
        mBtnReveal.setLabel(rev ? "隐藏明文" : "显示明文");
        syncFields();
    };
    mBtnCopyJson.onClick = [this]() { copyJson(); };

    for (TextEdit* ed: {&mEditUin, &mEditA2, &mEditD2, &mEditD2Key}) {
        ed->setReadOnly(true);
        ed->setFontRole(FontRole::Mono);
        ed->setPlaceholder("无数据");
    }

    mCopyUin.onClick = [this]() {
        if (mCtx && mCred.valid && !mCred.uin.empty()) {
            Pal::setClipboardText(mCred.uin, mCtx->window());
        }
    };
    mCopyA2.onClick = [this]() {
        if (mCtx && mCred.valid && !mCred.a2.empty()) {
            Pal::setClipboardText(Util::toHex(mCred.a2, false), mCtx->window());
        }
    };
    mCopyD2.onClick = [this]() {
        if (mCtx && mCred.valid && !mCred.d2.empty()) {
            Pal::setClipboardText(Util::toHex(mCred.d2, false), mCtx->window());
        }
    };
    mCopyD2Key.onClick = [this]() {
        if (mCtx && mCred.valid) {
            Pal::setClipboardText(Util::toHex(std::span<const std::uint8_t>(mCred.d2Key), false), mCtx->window());
        }
    };

    for (Widget* w: std::initializer_list<Widget*>{&mBtnRefresh,
                                                   &mBtnReveal,
                                                   &mBtnCopyJson,
                                                   &mEditUin,
                                                   &mEditA2,
                                                   &mEditD2,
                                                   &mEditD2Key,
                                                   &mCopyUin,
                                                   &mCopyA2,
                                                   &mCopyD2,
                                                   &mCopyD2Key}) {
        addChild(w);
    }
}

void CredentialPane::applyCredential(const SessionCredential& cred) {
    mCred = cred;
    syncFields();
}

void CredentialPane::refreshFromHost() {
    if (!mHost) {
        return;
    }
    const auto cred = mHost->credential();
    if (!cred.has_value() || !cred->valid) {
        mCred = {};
        syncFields();
        return;
    }

    applyCredential(*cred);
    logGeneral("已刷新凭据");
}

void CredentialPane::syncFields() {
    mEditUin.setText(mCred.valid ? mCred.uin : std::string{}, false);
    mEditA2.setPasswordMode(!mReveal);
    mEditD2.setPasswordMode(!mReveal);
    mEditD2Key.setPasswordMode(!mReveal);

    mEditA2.setText(mCred.valid ? Util::toHex(mCred.a2, false) : std::string{}, false);
    mEditD2.setText(mCred.valid ? Util::toHex(mCred.d2, false) : std::string{}, false);
    mEditD2Key.setText(mCred.valid ? Util::toHex(std::span<const std::uint8_t>(mCred.d2Key), false) : std::string{},
                       false);
    invalidate();
}

void CredentialPane::copyJson() const {
    if (!mCtx || !mCred.valid)
        return;
    Util::JsonValue::Object obj;
    obj.emplace_back("uin", mCred.uin);
    obj.emplace_back("a2", Util::toHex(mCred.a2, false));
    obj.emplace_back("d2", Util::toHex(mCred.d2, false));
    obj.emplace_back("d2Key", Util::toHex(std::span<const std::uint8_t>(mCred.d2Key), false));
    Pal::setClipboardText(Util::dumpJson(Util::JsonValue(std::move(obj)), true), mCtx->window());
    logGeneral("已复制凭据 JSON");
}

void CredentialPane::onLayout() {
    constexpr float kSubH = 30.0f;
    const float     ty    = mRect.y + 3.0f;
    mBtnRefresh.setRect({mRect.x + 6.0f, ty, 72.0f, 24.0f});
    mBtnReveal.setRect({mRect.x + 82.0f, ty, 96.0f, 24.0f});
    mBtnCopyJson.setRect({mRect.x + 190.0f, ty, 106.0f, 24.0f});

    const float labelW = 110.0f;
    const float btnW   = 70.0f;
    const float editX  = mRect.x + labelW;
    const float editW  = std::max(80.0f, mRect.w - labelW - btnW - 22.0f);
    const float copyX  = editX + editW + 6.0f;

    float ry = mRect.y + kSubH + 6.0f;
    mEditUin.setRect({editX, ry, editW, 23.0f});
    mCopyUin.setRect({copyX, ry, btnW, 23.0f});
    ry += 27.0f;

    mEditA2.setRect({editX, ry, editW, 23.0f});
    mCopyA2.setRect({copyX, ry, btnW, 23.0f});
    ry += 27.0f;

    mEditD2.setRect({editX, ry, editW, 23.0f});
    mCopyD2.setRect({copyX, ry, btnW, 23.0f});
    ry += 27.0f;

    mEditD2Key.setRect({editX, ry, editW, 23.0f});
    mCopyD2Key.setRect({copyX, ry, btnW, 23.0f});
}

void CredentialPane::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();
    canvas.fillRect(mRect, tk.editorSurface);
    canvas.fillRect({mRect.x, mRect.y, mRect.w, 30.0f}, tk.panelSurface);
    canvas.drawLine({mRect.x, mRect.y + 29.5f}, {mRect.right(), mRect.y + 29.5f}, tk.strokeSubtle, 1.0f);
    canvas.drawLine({mRect.x + 184.0f, mRect.y + 7.0f}, {mRect.x + 184.0f, mRect.y + 23.0f}, tk.strokeSubtle, 1.0f);

    const char* const labels[4] = {"UIN：", "A2：", "D2：", "D2Key (16B)："};
    const RectF       edits[4]  = {mEditUin.rect(), mEditA2.rect(), mEditD2.rect(), mEditD2Key.rect()};
    {
        ScopedClip clip(canvas, {mRect.x, mRect.y + 30.0f, mRect.w, std::max(0.0f, mRect.h - 30.0f)});
        for (int i = 0; i < 4; ++i) {
            if (edits[i].bottom() > mRect.y + 30.0f && edits[i].y < mRect.bottom()) {
                canvas.drawText(labels[i],
                                {mRect.x + 12.0f, edits[i].y, 94.0f, 24.0f},
                                FontRole::UiRegular,
                                tk.textSecondary,
                                HAlign::Right,
                                VAlign::Center,
                                false);
            }
        }
        for (Widget* ch: mChildren) {
            if (ch == &mBtnRefresh || ch == &mBtnReveal || ch == &mBtnCopyJson)
                continue;
            if (ch->rect().bottom() <= mRect.bottom() + 20.0f) {
                ch->paint(canvas);
            }
        }
    }

    mBtnRefresh.paint(canvas);
    mBtnReveal.paint(canvas);
    mBtnCopyJson.paint(canvas);
}

} // namespace PacketHelper::UI
