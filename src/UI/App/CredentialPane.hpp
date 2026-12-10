#pragma once

#include <CloverUIKit/Framework/Controls.hpp>
#include <CloverUIKit/Framework/TextEdit.hpp>
#include <CloverUIKit/Framework/Widget.hpp>

#include "Core/PacketTypes.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class CredentialPane final : public Widget {
public:
    explicit CredentialPane(HostController* host = nullptr);

    void setHost(HostController* host) noexcept {
        mHost = host;
    }
    void applyCredential(const SessionCredential& cred);
    void refreshFromHost();

    void onLayout() override;
    void paint(Canvas& canvas) override;

private:
    void syncFields();
    void copyJson() const;

    HostController*   mHost{};
    SessionCredential mCred;
    bool              mReveal{false};

    ToolButton mBtnRefresh{IconId::Refresh, "刷新"};
    ToolButton mBtnReveal{IconId::EyeShow, "显示明文", true};
    ToolButton mBtnCopyJson{IconId::Copy, "复制 JSON"};

    TextEdit mEditUin{false};
    TextEdit mEditA2{false};
    TextEdit mEditD2{false};
    TextEdit mEditD2Key{false};

    Button mCopyUin{"复制", false, IconId::Copy};
    Button mCopyA2{"复制", false, IconId::Copy};
    Button mCopyD2{"复制", false, IconId::Copy};
    Button mCopyD2Key{"复制", false, IconId::Copy};
};

} // namespace PacketHelper::UI
