// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "paint.hpp"
#include "stage.hpp"
#include "audio/audio_decoder.hpp"
#include "core/session.hpp"
#include "core/session_file.hpp"
#include <functional>
#include <future>
#include <set>

namespace lab {
namespace ui {
enum class Action {
    None,
    Surface,
    Menu,
    NewSession,
    OpenSession,
    OpenRecent,
    OpenRecentItem,
    ClearRecent,
    SaveSession,
    SaveSessionAs,
    SaveBundle,
    ExportArchive,
    ImportArchive,
    Import,
    Demo,
    Exit,
    Setup,
    AudioSettings,
    Reset,
    Camera,
    Tracks,
    Collapse,
    Theme,
    Fullscreen,
    Values,
    Help,
    Home,
    Stop,
    Play,
    Pause,
    Next,
    Loop,
    Seek,
    OutputPopup,
    OutputVolume,
    ClearClip,
    ToggleLimiter,
    ResetOutputVolume,
    Zoom,
    Fit,
    WaveZoom,
    WaveZoomSlider,
    Timeline,
    Brace,
    VerticalScroll,
    Ruler,
    Tempo,
    Meter,
    Gain,
    TrackOn,
    TracksMenu,
    Snap,
    Follow,
    SourceBadge,
    SourceProps,
    MacroAllOn,
    MacroAllOff,
    MacroSelectedOn,
    MacroSoloOn,
    MacroSelectAll,
    Assign,
    Range,
    Start,
    End,
    Move,
    TrimLeft,
    TrimRight,
    ClipMenu,
    DuplicateClip,
    DeleteClip,
    Delete,
    Name,
    TrackMenu,
    Rename,
    Color,
    Grid,
    SmoothNavigation,
    Scroll
};
struct Hit {
    Rect box{};
    Action action = Action::None;
    int index = -1, clip = -1;
};
struct Panel {
    std::vector<Hit> zones;
    Hit held{};
    visage::Point mouse{-1, -1};
    Hit find(visage::Point p) const;
    void add(Rect r, Action a, int i = -1, int clip = -1);
};
struct TransportViewState {
    bool minimized = false;
    float amount = 0;
    void tick(double dt) {
        float delta = float(dt / .15);
        amount = clamp(amount + (minimized ? delta : -delta));
    }
};
float normToOutGainDb(float u);
float outGainDbToNorm(float db);
size_t sessionAudioBytes(const Session&);
struct Shell {
    TransportViewState transportView;
    double phase = 0;
    Panel panel;
    Session session = Session::empty();
    DeviceIdentity console = nextDeviceIdentity("mixing-console", "Mixing Console", {});
    string sessionTitle = "Untitled";
    bool sessionDirty = false;
    std::vector<RecentEntry> recentSessions;
    bool recentSubmenuOpen = false;
    Rect fileMenuRect{}, recentTriggerRect{}, recentMenuRect{};
    bool dark = false, grid = true, follow = true;
    bool smoothNavigation = true;
    int menu = -1;
    string displaySessionTitle() const { return sessionTitle + (sessionDirty ? " *" : ""); }
    unsigned audioSampleRate = 48000;
    bool outputOffline = false;
    string audioDriverName = "WASAPI";
    string auditionLabel = "MAIN L/R";
    size_t loadedAudioBytes = 0;
    float outGainDb = 0.f;
    float outPeakL = 0.f, outPeakR = 0.f;
    SourceLevels sourceLevels;
    bool limiterEnabled = true, limiting = false, clipped = false;
    double limHoldUntil = 0;
    bool draggingOutput = false, outputPopupOpen = false;
    Rect outButtonRect{}, outSliderRect{}, meterRect{}, outputPopupRect{}, barRect{}, displayRect{};
    std::function<void()> onSessionChanged;
    std::function<void(bool playing, double seekSec, bool doSeek)> onTransportChanged;
    std::function<void(Action)> onSessionAction;
    float barWidth(float windowWidth) const;
    bool isLimitingActive() const { return limiterEnabled && (limiting || phase < limHoldUntil); }
    string outputGainLabel() const;
    string audioInfoLine() const;
    void openOutputPopup();
    void notifySessionChanged() const;
    void notifyTransportChanged(bool doSeek) const;
    bool transport(Action action);
    void draw(Canvas&, Paint&, float w, float h, bool showTracks, bool values);
    Hit click(visage::Point);
    void move(visage::Point);
    void drag(float x);
    bool overMenu(visage::Point p) const;
};
struct ImportResult {
    std::vector<Track> tracks;
    uint64_t generation = 0;
    double dropSeconds = 0.0;
    int targetTrack = -1;
    int failed = 0;
    bool budgetExceeded = false;
    string error;
};
struct Tracks : visage::ApplicationWindow {
    Tracks(Shell&, Paint&, SourceRegistry&);
    Shell& shell;
    Paint& paint;
    SourceRegistry& registry;
    Panel panel;
    int selected = -1, editing = -1, selectionAnchor = -1;
    std::set<int> selectedTracks;
    int selectedClipTrack = -1, selectedClipIdx = -1;
    std::u32string draft;
    size_t caret = 0;
    bool selectAll = false;
    void rename(int i);
    void finishRename(bool save);
    bool editKey(const visage::KeyEvent&);
    bool receivesTextInput() override { return editing >= 0; }
    void textInput(const string&) override;
    float scroll = 0, heightScale = 0, viewHeight = 1, dragY = 0;
    bool zoomDrag = false, snap = true;
    float waveformZoom = 0.0f; // 0.0 = 0% (1.0x), 1.0 = 300% (4.0x)
    Rect waveZoomPopupRect{}, waveZoomSliderRect{};
    bool draggingWaveZoom = false;
    double offset = 0, zoom = 1, anchor = 0, clipStart = 0, gridStep = 1.0;
    float laneWidth = 1, laneHeight = 1;
    Hit active{}, popup{};
    bool reordering = false;
    int reorderFrom = -1, reorderInsert = -1;
    float reorderStartY = 0.f;
    int dragClipTargetTrack = -1;
    double dragClipTargetStart = 0.0;
    bool dragClipValid = false;
    enum class SourceOverlay { None, Properties, Icons };
    SourceOverlay sourceOverlay = SourceOverlay::None;
    std::vector<SourceId> sourceTargets;
    visage::Point sourceAnchor{};
    Rect sourceMenuRect{}, sourceLevelRect{};
    std::vector<Stage::Control> sourceControls;
    bool draggingSourceLevel = false;
    bool fileDragActive = false;
    float fileDragX = 0.f, fileDragY = 0.f;
    int fileDragCount = 0;
    int fileDragSupported = 0;
    std::function<std::vector<fs::path>(void*)> fileDialogFn;
    std::future<ImportResult> job;
    uint64_t importGen = 0;
    string status;
    void cancelImport();
    std::vector<size_t> selectedTrackIndices() const;
    std::vector<TrackId> selectedTrackIds() const;
    void openSourcePropertiesForSelected(visage::Point pos);
    void deleteSelectedTracks();
    float waveformZoomScale() const { return 1.0f + 3.0f * std::clamp(waveformZoom, 0.f, 1.f); }
    double timelineLength() const;
    void updateCursor(visage::Point p);
    void open();
    void importFromDialog(void* ownerWindow = nullptr);
    void loadWaves(std::vector<fs::path>, double dropSeconds = 0.0, int targetTrack = -1);
    void poll();
    void resetView();
    void scale(double factor, float x = -1);
    void resizeLanes(float factor, float y);
    void draw(Canvas&) override;
    void mouseDown(const visage::MouseEvent&) override;
    void mouseDrag(const visage::MouseEvent&) override;
    void mouseUp(const visage::MouseEvent&) override;
    void mouseEnter(const visage::MouseEvent& e) override {
        panel.mouse = e.position;
        updateCursor(e.position);
    }
    void mouseExit(const visage::MouseEvent&) override {
        setCursorStyle(visage::MouseCursor::Arrow);
    }
    void mouseMove(const visage::MouseEvent& e) override {
        panel.mouse = e.position;
        updateCursor(e.position);
        redraw();
    }
    bool mouseWheel(const visage::MouseEvent&) override;
    bool keyPress(const visage::KeyEvent&) override;
    bool receivesDragDropFiles() override { return true; }
    bool receivesMultipleDragDropFiles() override { return true; }
    void dragFilesEnter(const std::vector<string>& paths) override;
    void dragFilesMove(float x, float y, const std::vector<string>& paths) override;
    void dragFilesExit() override;
    void dropFiles(const std::vector<string>& paths) override;
    void dropFilesAt(float x, float y, const std::vector<string>& paths) override;
    void focusChanged(bool focus, bool) override {
        if (!focus) {
            if (editing >= 0)
                finishRename(true);
            active = panel.held = {};
            popup = {};
            reordering = false;
            reorderFrom = reorderInsert = -1;
            draggingSourceLevel = false;
            sourceOverlay = SourceOverlay::None;
            fileDragActive = false;
        }
    }
    double seconds(float x) const;
    int laneAtY(float y) const;
};
} // namespace ui
} // namespace lab
