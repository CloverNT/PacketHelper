#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <CloverUIKit/Framework/Controls.hpp>
#include <CloverUIKit/Framework/PopupMenu.hpp>
#include <CloverUIKit/Framework/TableView.hpp>
#include <CloverUIKit/Framework/Widget.hpp>

#include "Core/PacketTypes.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class RulesPane final : public Widget {
public:
    struct RuleItem {
        bool        enabled{true};
        int         streamPreset{0};
        MatchMode   matchMode{MatchMode::Substring};
        std::string pattern;
        RuleAction  action{RuleAction::Observe};
        std::string payloadHex;
    };

    explicit RulesPane(HostController* host = nullptr);

    void setHost(HostController* host) noexcept {
        mHost = host;
    }
    void loadFromDisk();
    bool saveToDisk() const;
    void applyRulesToCore();

    void addRuleForPacket(std::string_view command, PacketKind kind);

    [[nodiscard]] bool isDirty() const noexcept {
        return mDirty;
    }

    std::function<void(bool dirty)> onDirtyChanged;

    void onLayout() override;
    void paint(Canvas& canvas) override;

private:
    enum ColId { ColEnable = 0, ColStream, ColMatch, ColPattern, ColAction, ColPayload };

    [[nodiscard]] static std::uint8_t     kindMaskForPreset(int preset) noexcept;
    [[nodiscard]] static std::string_view presetName(int preset) noexcept;
    [[nodiscard]] static std::string_view matchName(MatchMode mode) noexcept;
    [[nodiscard]] static std::string_view actionName(RuleAction act) noexcept;
    [[nodiscard]] static std::string      validateRuleWarning(const RuleItem& r, bool& isError);

    void                setDirty(bool d);
    TableView::CellData queryCell(int row, int colId) const;
    void                handleCellClick(int row, int colId);
    void                handleRowDoubleClick(int row, int colId);
    void                showRowContextMenu(int row, PointF screenPt);

    HostController*       mHost{};
    std::vector<RuleItem> mRules;
    bool                  mDirty{false};

    ToolButton mBtnAdd{IconId::Add, "新建规则"};
    ToolButton mBtnDel{IconId::Delete, "删除"};
    ToolButton mBtnUp{IconId::MoveUp, {}};
    ToolButton mBtnDown{IconId::MoveDown, {}};
    Button     mBtnApply{"应用规则", true};
    ToolButton mBtnReload{IconId::Refresh, "还原"};

    TableView mTable;
    PopupMenu mMenu;
};

} // namespace PacketHelper::UI
