// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/stage.hpp"
#include "paint.hpp"
namespace lab::ui {
struct Stage {
    SourceRegistry registry;
    WorkspaceLayout layout;
    int live = 0;
    enum class Drag { None, Desk, Cloud, Source, Level, Resize, Marquee };
    enum class Popup { None, Arrange, Properties, Icons, Confirm, Console, Set, Audition, Hidden };
    enum class Field {
        Order,
        Preset,
        Signal,
        Link,
        Connector,
        Mic,
        Phantom,
        Level,
        Step,
        Close,
        Pick,
        IconChoice,
        ColorChoice,
        HideSource,
        ShowSource,
        ShowAll,
        Set,
        RenameBoard,
        Group,
        AuditionChoice
    };
    struct Control {
        Rect box;
        Field field;
        int value;
    };
    Drag drag = Drag::None;
    Popup popup = Popup::None;
    std::vector<Control> controls;
    SourceId active;
    std::vector<SourceId> propertyTargets;
    std::vector<SourceId> hiddenList;
    int hiddenScroll = 0;
    visage::Point mouse{-1, -1}, menuPoint;
    Location grip;
    Rect menu{}, level{};
    PatchBay bay;
    std::optional<std::pair<GroupSet, bool>> command;
    bool renameBoardCommand = false;
    std::optional<std::pair<std::vector<SourceId>, unsigned>> colorCommand;
    bool hiddenChanged = false;
    float collisionWood = 10.f;
    string auditionSocket;
    AuditionTarget auditionCurrent{};
    std::optional<AuditionTarget> auditionCommand;
    std::map<SourceId, std::array<float, sourceDb.size()>> brightness;
    double lastLight = -1;
    void updateLamps(const SourceLevels&, const Theme&, double time);
    std::set<SourceId> selection, initial;
    std::map<SourceId, Location> origins;
    Location anchor, cursor;
    Rect marquee{}, accept{}, cancel{};
    bool resizeX = false, resizeY = false, moved = false, connectorClick = false;
    std::optional<Cable> held, original, proposal;
    string warning, feedback, trace;
    bool sync(const Session&, const Layout&, float wood);
    void release(Location p, const Layout&);
    void finish(bool connect, const Layout&);
    void patch(SourceId source, string input, const Layout&);
    string port(Location, const Layout&) const;
    string outputPort(Location world, const Layout&) const;
    std::optional<SourceId> socket(Location) const;
    void openAuditionMenu(string socketId, visage::Point screenPos, AuditionTarget current);
    bool handle(Location, const Layout&, float wood) const;
    void wires(Canvas&, Paint&, const Layout&, const Values&, const Camera&, float, float, float);
    void hardware(Canvas&, Paint&, const Layout&, const Camera&, float, float, float);
    void resetPatch() {
        held.reset();
        original.reset();
        proposal.reset();
        popup = Popup::None;
    }
    void scrollPopup(int delta);
    void dismiss() {
        popup = Popup::None;
        drag = Drag::None;
        controls.clear();
        hiddenScroll = 0;
    }
    bool down(const visage::MouseEvent&, Location world, const Layout&, float wood);
    bool move(Location world, float screenX, const Layout&, float wood, float zoom = 1);
    void draw(Canvas&, Paint&, const Camera&, float width, float height);
    void drawMenu(Canvas&, Paint&, float width, float height);
};
string auditionLabel(AuditionTarget target, const Layout& board);
const char* sourceIconAsset(Icon icon);
void applySourceProperty(SourceRegistry& registry, const std::vector<SourceId>& targets,
                         Stage::Field field, int value);
void applySourceLevel(SourceRegistry& registry, const std::vector<SourceId>& targets, float dbu);
void drawSourcePropertiesPopup(Canvas& c, Paint& paint, const SourceRegistry& registry,
                               const std::vector<SourceId>& targets, bool iconsMode,
                               visage::Point menuPoint, visage::Point mouse, float width, float height,
                               Rect& outMenu, Rect& outLevel, std::vector<Stage::Control>& outControls,
                               bool allowHide = true);
} // namespace lab::ui
