#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <CloverUIKit/Framework/DockWorkspace.hpp>
#include <CloverUIKit/Framework/FloatingWindow.hpp>
#include <CloverUIKit/Framework/ModalDialog.hpp>
#include <CloverUIKit/Framework/PopupMenu.hpp>
#include <CloverUIKit/Framework/UiContext.hpp>
#include <CloverUIKit/Pal/Platform.hpp>
#include <CloverUIKit/Util/Settings.hpp>

#include "App/CaptureView.hpp"
#include "App/ComposerView.hpp"
#include "App/CredentialPane.hpp"
#include "App/InspectorPanes.hpp"
#include "App/OutputPane.hpp"
#include "App/PropertyPane.hpp"
#include "App/RulesPane.hpp"
#include "App/StatusBar.hpp"
#include "App/TitleBar.hpp"
#include "App/ToolBar.hpp"
#include "Core/PacketTypes.hpp"
#include "Data/PacketStore.hpp"
#include "Data/SendWorker.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class UiApp;

class MainWindow {
public:
    MainWindow(HostController& host, UiApp& app, PacketStore& store, PlatformWindow& window);
    ~MainWindow();

    bool initialize();

    void                     onPaint(Canvas& canvas);
    void                     onResize(SizeF dipSize);
    void                     onMouseMove(PointF pos, std::uint8_t mods);
    void                     onMouseDown(PointF pos, MouseButton btn, std::uint8_t mods);
    void                     onMouseUp(PointF pos, MouseButton btn, std::uint8_t mods);
    void                     onMouseDoubleClick(PointF pos, MouseButton btn, std::uint8_t mods);
    void                     onMouseWheel(PointF pos, float deltaY, std::uint8_t mods);
    void                     onMouseLeave();
    bool                     onKeyDown(Key key, std::uint8_t mods);
    void                     onKeyUp(Key key, std::uint8_t mods);
    void                     onTextInput(std::string_view utf8);
    void                     onImeComposition(std::string_view utf8Comp);
    void                     onFocusChanged(bool focused);
    void                     onActiveChanged(bool active);
    void                     onThemeChanged();
    void                     onTick();
    void                     onWakeup();
    [[nodiscard]] CaptionHit onHitTestCaption(PointF pos) const;
    bool                     onCloseRequested();

private:
    struct PendingFloatingOp {
        enum class Kind : std::uint8_t { DockBack = 0, Close = 1 };
        Kind                    kind{Kind::DockBack};
        int                     floatingId{-1};
        std::optional<DockZone> targetZone;
    };

    void layoutRoot();
    void drainQueues();
    void updateStatusTelemetry();
    void applyThemeToChrome();
    bool handleGlobalShortcut(Key key, std::uint8_t mods);

    [[nodiscard]] FloatingHostWindow* findFloatingById(int floatingId) noexcept;
    [[nodiscard]] FloatingHostWindow* findFloatingPane(std::string_view paneId) noexcept;
    void                              bindFloatingCallbacks(FloatingHostWindow& fw);
    void                              floatToolPane(std::string_view      paneId,
                                                    bool                  liveDrag,
                                                    PointF                cursorScreenDip,
                                                    PointF                grabOffset,
                                                    const WindowGeometry* savedGeom = nullptr);
    void floatDocument(int docId, bool liveDrag, PointF cursorScreenDip, PointF grabOffset);
    void toggleToolPaneVisibility(std::string_view paneId);
    void updateFloatingDockGuide(int floatingId, PointF cursorScreenDip);
    void onFloatingSystemMove(int floatingId, PointF cursorScreenDip);
    void onFloatingSystemMoveEnd(int floatingId, PointF cursorScreenDip);
    void
    queueFloatingOp(PendingFloatingOp::Kind kind, int floatingId, std::optional<DockZone> targetZone = std::nullopt);
    void processPendingFloatingOps();
    void dockAllFloatingWindows();
    void closeAllFloatingWindowsForShutdown();
    void saveFloatingLayout(Util::Settings& s) const;
    void restoreFloatingLayout(const Util::Settings& s);

    void createNewComposer(const PacketRecord* seed = nullptr);
    void setCapturePaused(bool paused);
    void openSessionDialog();
    void saveSessionDialog();
    void importProtoFolderDialog();
    void importProtoFilesDialog();
    void importCmdMapDialog();

    void doImportSession(const std::filesystem::path& path);
    void doExportSession(const std::filesystem::path& path);

    [[nodiscard]] std::vector<MenuItem> buildMenu(int menuIndex);
    [[nodiscard]] std::vector<MenuItem> buildProtoToolsMenu();

    Widget* topTargetAt(PointF pos);

    HostController& mHost;
    UiApp&          mApp;
    PacketStore&    mStore;
    PlatformWindow& mWindow;
    UiContext       mUiCtx;
    Util::Settings  mSettings;

    std::unique_ptr<SendWorker> mSendWorker;

    TitleBar      mTitleBar;
    ToolBar       mToolBar;
    DockWorkspace mWorkspace;
    StatusBar     mStatusBar;
    ModalOverlay  mModal;
    PopupMenu     mQuickMenu;

    CaptureView    mCaptureView;
    StructurePane  mStructurePane;
    BytesPane      mBytesPane;
    TextPane       mTextPane;
    PropertyPane   mPropertyPane;
    OutputPane     mOutputPane;
    RulesPane      mRulesPane;
    CredentialPane mCredentialPane;

    int           mCaptureDocId{-1};
    int           mNextComposerNum{1};
    bool          mPaused{false};
    int           mChannelPollTicks{};
    std::uint64_t mThemeListenerId{};
    std::uint64_t mSchemaListenerId{};

    std::unordered_map<int, ComposerView*>           mLiveComposers;
    std::vector<std::unique_ptr<FloatingHostWindow>> mFloatingWindows;
    std::vector<PendingFloatingOp>                   mPendingFloatingOps;
    int                                              mNextFloatingId{1};
    int                                              mLiveTearOffFloatingId{-1};
    PointF                                           mLiveTearOffGrabOffset{};

    std::vector<PacketRecord>       mDrainScratch;
    std::vector<SendWorker::Result> mSendResultsScratch;
    Widget*                         mRootHovered{};
};

} // namespace PacketHelper::UI
