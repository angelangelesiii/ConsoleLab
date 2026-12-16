// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "paint.hpp"
#include "core/session.hpp"
#include <future>

namespace lab {
namespace ui {
enum class Action {
    None,
    Surface,
    Menu,
    Import,
    Demo,
    Exit,
    Setup,
    Reset,
    Camera,
    Tracks,
    Theme,
    Fullscreen,
    Values,
    Help,
    Home,
    Stop,
    Play,
    Loop,
    Seek,
    Zoom,
    Ruler,
    Tempo,
    Meter,
    Gain,
    Solo,
    Mute,
    Route,
    Assign,
    Range,
    Start,
    End,
    Move,
    Delete,
    Grid,
    Choose,
    Folder,
    Cancel,
    Load,
    Scroll
};
struct Hit {
    Rect box{};
    Action action = Action::None;
    int index = -1, clip = -1;
};
struct Panel {
    std::vector<Hit> zones;
    visage::Point mouse{-1, -1};
    Hit find(visage::Point p) const;
    void add(Rect r, Action a, int i = -1, int clip = -1);
};
struct Shell {
    Panel panel;
    Session session = Session::example();
    bool dark = false, grid = true, seek = false;
    Rect rail{};
    int menu = -1;
    bool transport(Action action);
    void draw(Canvas&, Paint&, float w, float h, bool showTracks, bool values);
    Hit click(visage::Point);
    void move(visage::Point);
    void drag(float x);
    bool overMenu(visage::Point p) const;
};
struct ImportResult {
    std::vector<Track> tracks;
    int failed = 0;
};
struct Tracks : visage::ApplicationWindow {
    Tracks(Shell&, Paint&, const Layout&);
    Shell& shell;
    Paint& paint;
    const Layout& board;
    Panel panel;
    int first = 0, selected = -1;
    double offset = 0, zoom = 1, anchor = 0, clipStart = 0;
    float laneWidth = 1, laneHeight = 1;
    Hit active{}, popup{};
    bool files = false;
    fs::path folder;
    std::vector<fs::path> entries, chosen;
    int fileTop = 0;
    std::future<ImportResult> job;
    string status;
    void open();
    void browse(fs::path);
    void loadWaves(std::vector<fs::path>);
    void poll();
    void resetView();
    void scale(double factor);
    void draw(Canvas&) override;
    void mouseDown(const visage::MouseEvent&) override;
    void mouseDrag(const visage::MouseEvent&) override;
    void mouseUp(const visage::MouseEvent&) override { active = {}; }
    void mouseMove(const visage::MouseEvent& e) override {
        panel.mouse = e.position;
        redraw();
    }
    bool mouseWheel(const visage::MouseEvent&) override;
    bool keyPress(const visage::KeyEvent&) override;
    bool receivesDragDropFiles() override { return true; }
    bool receivesMultipleDragDropFiles() override { return true; }
    void dropFiles(const std::vector<string>& paths) override;
    void focusChanged(bool focus, bool) override {
        if (!focus) {
            active = {};
            popup = {};
        }
    }
    void drawBrowser(Canvas&);
    double seconds(float x) const;
};
} // namespace ui
} // namespace lab
