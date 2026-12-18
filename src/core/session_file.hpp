// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stage.hpp"
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lab {

inline constexpr int kSessionSchemaVersion = 2;
inline constexpr char kSessionFormatTag[] = "ConsoleLabSession";
inline constexpr char kSessionExtension[] = ".clsession";
inline constexpr char kDefaultBoardId[] = "mixing-console-1";
inline constexpr char kDefaultBoardName[] = "Mixing Console 1";

struct DeviceIdentity {
    string id, displayName;
};
DeviceIdentity nextDeviceIdentity(const string& typeId, const string& typeName,
                                  const std::vector<DeviceIdentity>& devices);
bool renameDevice(DeviceIdentity& device, string name, const std::vector<DeviceIdentity>& devices);

struct ClipRef {
    double start = 0.0;
    double length = 0.0;
    double sourceOffset = 0.0;
    double sourceDuration = 0.0;
    string relativePath; // UTF-8 forward-slash relative to .clsession parent dir (optional)
    string absolutePath; // UTF-8 generic fallback path
};

struct TrackRecord {
    TrackId id = 0;
    string name;
    float gain = 0.0f;
    bool on = true;
    unsigned color = 0;
    unsigned channels = 1;
    std::vector<ClipRef> clips;
};

struct SourceMeta {
    Properties properties;
    Icon icon = Icon::Auto;
    bool hidden = false;
};

struct SessionDocument {
    int schemaVersion = kSessionSchemaVersion;
    int sourceSchemaVersion = kSessionSchemaVersion;
    bool loadedFromLegacy = false;
    string boardId = kDefaultBoardId;
    string boardName = kDefaultBoardName;

    // Console topology & simulated live inputs
    int inputs = 22;
    Counts counts{16, 3};
    int aux = 4;
    int liveCount = 0;

    // Console controls, scribble strips, and audition target
    Values controls;
    std::map<string, string> scribbleNames;
    AuditionTarget audition{AuditionBus::Main, AuditionLegs::Stereo};

    // Workspace layout & camera
    Location deskPos{};
    Rect cloudRect{};
    int cloudColumns = 1;
    std::optional<Arrangement> cloudAutomatic = Arrangement::Type;
    std::map<SourceId, Location> cloudPositions;
    Camera camera{};
    int cameraView = 5;

    // Timeline & tracks
    bool demo = false;
    TrackId nextId = 1;
    double cursor = 0.0;
    double loopIn = 0.0;
    double loopOut = 0.0;
    bool cycling = false;
    bool bars = true;
    int bpm = 96;
    int beats = 4;
    std::vector<TrackRecord> tracks;

    // Source Cloud per-source metadata & PatchBay cables
    std::map<SourceId, SourceMeta> sourceMeta;
    std::vector<Cable> cables;
};

struct MissingMediaItem {
    string key;          // Lookup key matching clipMediaKey(clip)
    string displayName;  // Filename for display
    string expectedPath; // Human-readable expected path
    fs::path relinkedPath;
};

struct MediaResolution {
    std::map<string, fs::path> resolved;
    std::vector<MissingMediaItem> missing;
};

string pathToUtf8(const fs::path& p);
fs::path utf8ToPath(const string& s);

SessionDocument captureSessionDocument(const Spec& spec, const Values& controls,
                                       const std::map<string, string>& scribbleNames,
                                       AuditionTarget audition, const Session& session,
                                       const SourceRegistry& registry, const PatchBay& bay,
                                       const WorkspaceLayout& layout, int liveCount,
                                       Camera camera, int cameraView, const fs::path& sessionFile,
                                       string sessionBoardName = kDefaultBoardName,
                                       string boardId = kDefaultBoardId);

Json serializeSessionDocument(const SessionDocument& doc);
SessionDocument deserializeSessionDocument(const Json& json);

void writeSessionFile(const fs::path& file, const SessionDocument& doc);
SessionDocument readSessionFile(const fs::path& file);

string clipMediaKey(const ClipRef& clip);
MediaResolution resolveSessionMedia(const SessionDocument& doc, const fs::path& sessionFile);
int matchMissingMediaInFolder(std::vector<MissingMediaItem>& missing, const fs::path& folder);

// Deterministic hash of editable session state (excluding transient cursor & camera) for dirty tracking.
uint64_t computeSessionStateFingerprint(const Spec& spec, const Values& controls,
                                        const std::map<string, string>& scribbleNames,
                                        AuditionTarget audition, const Session& session,
                                        const SourceRegistry& registry, const PatchBay& bay,
                                        const WorkspaceLayout& layout, int liveCount,
                                        const string& sessionBoardName = kDefaultBoardName,
                                        const string& boardId = kDefaultBoardId);

struct RecentEntry {
    fs::path path;
    string name;
};

struct RecentSessions {
    static constexpr size_t kMaxEntries = 10;
    std::vector<RecentEntry> entries;

    void add(const fs::path& path);
    void remove(const fs::path& path);
    void clear();
    void load(const fs::path& configFile);
    void save(const fs::path& configFile) const;
};

} // namespace lab
