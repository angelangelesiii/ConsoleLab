// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "session.hpp"
#include <compare>
#include <optional>
#include <set>
namespace lab {
struct SourceId {
    TrackId track = 0; // Zero is reserved for simulated live inputs.
    unsigned channel = 0;
    auto operator<=>(const SourceId&) const = default;
    bool live() const { return track == 0; }
};
enum class Connector { Xlr, Trs, Ts };
enum class Signal { Microphone, Line, Instrument, Custom };
enum class Arrangement { Number, Type, Name };
struct Properties {
    Signal signal = Signal::Line;
    Connector connector = Connector::Trs;
    bool balanced = true, condenser = false;
    float dbu = 4;
    bool requiresPhantom = false;
};
inline constexpr std::array<Properties, 5> presets{
    {{Signal::Microphone, Connector::Xlr, true, false, -50, false},
     {Signal::Microphone, Connector::Xlr, true, true, -36, true},
     {},
     {Signal::Line, Connector::Ts, false, false, -8, false},
     {Signal::Instrument, Connector::Ts, false, false, -20, false}}};
enum class Icon { Auto, Dynamic, Condenser, Ribbon, Electric, Bass, Acoustic, Drums, Keys };
using SourceLevels = std::map<SourceId, float>;
inline constexpr std::array sourceDb{-48, -24, -12, -6, 0};
int sourceSegments(float level);
struct Source {
    SourceId id;
    string name;
    unsigned number = 0, color = 0;
    Properties properties;
    Icon icon = Icon::Auto, suggested = Icon::Auto;
    bool hidden = false;
    Icon illustration() const;
};
struct SourceRegistry {
    std::map<SourceId, Source> sources;
    uint64_t revision = 0;
    int liveCount = -1;
    bool sync(const Session&, int live);
    SourceLevels levels(const Session&, double time) const;
    std::vector<SourceId> sourcesForTracks(const std::vector<TrackId>& trackIds) const;
    size_t hiddenCount() const;
};
struct Cable {
    SourceId source;
    string input;
    bool operator==(const Cable&) const = default;
};
struct PatchBay {
    std::map<SourceId, string> cables;
    SourceId at(const string& input) const;
    void reconcile(const SourceRegistry&, const Layout&);
    bool connect(const Cable&, const SourceRegistry&, const Layout&, bool confirmed = false);
    std::vector<Feed> feeds(const SourceRegistry&, const SourceLevels&, const Layout&,
                            const Values&) const;
};
string mismatch(const Properties&, const string& input);
string inputLabel(const string& input);
struct Location {
    float x = 0, y = 0;
};
enum class GroupSet {
    AllFaders,
    Inputs,
    Subgroups,
    Outputs,
    Aux,
    AuxSends,
    AuxMasters,
    FxSends,
    Pan,
    Eq,
    Listen,
    InheritNames,
    Reset,
    Disconnect
};
void setGroup(const Layout&, Values&, GroupSet, bool unityLevel = false);
string formatScribbleStripName(const string& raw, size_t maxCharsPerLine = 12, size_t maxLines = 2);
string resolveStripInheritedName(const Strip&, const PatchBay&, const SourceRegistry&, const Values&);
struct WorkspaceLayout {
    static constexpr float cellWidth = 90, cellHeight = 74, header = 26, margin = 9;
    static constexpr Location socketOffset{cellWidth * .5f + 5, 34};
    static constexpr float clearance = 2.f;
    static Rect grabTab(float width) { return {width * .5f - 42, -28, 84, 18}; }
    static Rect optionsTab(float width, float height) { return {width - 98, height + 11, 98, 22}; }
    static Rect boardNameTab(float height) { return {0, height + 11, 176, 22}; }
    Location desk{};
    Rect cloud{};
    std::map<SourceId, Location> positions;
    int columns = 1;
    std::optional<Arrangement> automatic = Arrangement::Type;
    void resize(const SourceRegistry&, float width, float height);
    void moveGroup(const std::map<SourceId, Location>& start, Location delta);
    void init(float deskWidth);
    void sync(const SourceRegistry&);
    void arrange(const SourceRegistry&, Arrangement);
    void place(SourceId, Location);
    bool clearOf(const Layout&, float wood, const PatchBay&) const;
    bool enforceClearance(const Layout&, float wood, const PatchBay&);
    Location moveCloud(Location delta, const Layout&, float wood, const PatchBay&);
    Location moveDesk(Location delta, const Layout&, float wood, const PatchBay&);
    void resize(const SourceRegistry&, float width, float height, const Layout&, float wood,
                const PatchBay&);
    Rect bounds(Rect console) const;

  private:
    std::vector<Rect> clearanceObstacles(const Layout&, float wood, const PatchBay&) const;
    void grow(float height);
    Location cell(size_t index) const;
};
} // namespace lab
