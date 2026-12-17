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
};
inline constexpr std::array<Properties, 5> presets{
    {{Signal::Microphone, Connector::Xlr, true, false, -50},
     {Signal::Microphone, Connector::Xlr, true, true, -36},
     {},
     {Signal::Line, Connector::Ts, false, false, -8},
     {Signal::Instrument, Connector::Ts, false, false, -20}}};
struct Source {
    SourceId id;
    string name;
    unsigned number = 0, color = 0;
    Properties properties;
};
struct SourceRegistry {
    std::map<SourceId, Source> sources;
    uint64_t revision = 0;
    int liveCount = -1;
    bool sync(const Session&, int live);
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
    std::vector<Feed> feeds(const SourceRegistry&, const Session&, const Layout&, const Values&,
                            double time) const;
};
string mismatch(const Properties&, const string& input);
string inputLabel(const string& input);
struct Location {
    float x = 0, y = 0;
};
struct WorkspaceLayout {
    static constexpr float cellWidth = 78, cellHeight = 58, header = 26, margin = 9;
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
    Rect bounds(Rect console) const;

  private:
    void grow(float height);
    Location cell(size_t index) const;
};
} // namespace lab
