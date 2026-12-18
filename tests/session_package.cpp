// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/session_package.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>

using namespace lab;
namespace {
void check(bool ok, const string& why) {
    if (!ok)
        throw std::runtime_error(why);
}

struct Scratch {
    fs::path root = fs::temp_directory_path() /
                    ("consolelab-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch() { check(fs::create_directory(root), "Cannot create fixture directory"); }
    ~Scratch() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

void write(const fs::path& file, const string& data) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << data;
    out.close();
    check(out.good(), "Cannot write fixture");
}
string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    check(in.good(), "Cannot read " + pathToUtf8(file));
    return {std::istreambuf_iterator<char>(in), {}};
}
void mustFail(auto operation) {
    try {
        operation();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Operation unexpectedly succeeded");
}

void roundTrip(const fs::path& root) {
    const auto source = root / "source" / "class.clsession";
    const auto dest = root / u8"セッション";
    const auto archive = root / u8"セッション.zip";
    const std::vector<string> names{"one/take.wav", "one/take.wav", "two/Take.wav",
                                    "two/歌.flac", "other/room.mp3"};
    const std::vector<string> bytes{string(180000, 'x'), string(180000, 'x'), "different", "music", "mp3"};
    SessionDocument doc;
    doc.boardId = kDefaultBoardId;
    doc.boardName = "Classroom Console";
    doc.nextId = 8;
    doc.controls["ch1.gain"] = .62f;
    doc.scribbleNames["ch1"] = "Lead\nVocal";
    doc.cables.push_back({{7, 0}, "ch1.line"});
    doc.sourceMeta[{7, 0}].icon = Icon::Drums;
    auto& tr = doc.tracks.emplace_back();
    tr.id = 7;
    tr.name = "Lead";
    tr.on = false;
    for (size_t i = 0; i < names.size(); ++i) {
        const auto audio = source.parent_path() / utf8ToPath(names[i]);
        write(audio, bytes[i]);
        auto& clip = tr.clips.emplace_back();
        clip.start = 2.0 * double(i);
        clip.length = 1.5;
        clip.sourceOffset = 0.25;
        clip.sourceDuration = 4;
        clip.relativePath = names[i];
        if (i == names.size() - 1) {
            clip.relativePath = "moved/room.mp3";
            clip.absolutePath = pathToUtf8(audio);
        }
    }
    const Json original = serializeSessionDocument(doc);
    writeSessionFile(source, doc);
    const auto bundle = saveSessionBundle(doc, source, dest);
    check(bundle.parent_path() == dest, "Unexpected bundle path");
    check(saveSessionBundle(doc, source, dest).parent_path() != dest, "Reused a project directory");
    exportSessionArchive(doc, source, archive);
    check(serializeSessionDocument(doc) == original, "Export changed source data");
    const auto savedZip = read(archive);
    check(savedZip.starts_with("PK"), "Expected a ZIP archive");
    fs::rename(dest, root / "moved");
    fs::remove_all(source.parent_path());
    mustFail([&] { saveSessionBundle(doc, source, root / "failed"); });
    mustFail([&] { exportSessionArchive(doc, source, archive); });
    check(!fs::exists(root / "failed") && read(archive) == savedZip, "Missing stem left partial output");

    const auto imported = importSessionArchive(archive);
    const auto second = importSessionArchive(archive);
    check(imported.parent_path() != second.parent_path(), "Reimport overwrote the project");
    for (auto file : {root / "moved" / bundle.filename(), imported, second}) {
        auto copy = readSessionFile(file);
        check(copy.boardId == doc.boardId && copy.boardName == doc.boardName,
              "Package lost the stable console identity or name");
        const auto media = resolveSessionMedia(copy, file);
        check(media.missing.empty() && media.resolved.size() == 4, "Missing or duplicated audio");
        auto& clips = copy.tracks.at(0).clips;
        check(clips.at(0).relativePath == clips.at(1).relativePath, "Duplicate references diverged");
        for (size_t i = 0; i < clips.size(); ++i) {
            auto& clip = clips[i];
            check(clip.absolutePath.empty() && clip.relativePath.starts_with("Audio/"), "Nonportable path");
            check(read(media.resolved.at(clipMediaKey(clip))) == bytes.at(i), "Wrong stem contents");
            clip.relativePath = tr.clips[i].relativePath;
            clip.absolutePath = tr.clips[i].absolutePath;
        }
        check(serializeSessionDocument(copy) == original, "Package lost session edits");
    }
}

// Use uncompressed fixture members to exercise imports independently of our exporter.
void makeZip(const fs::path& path, const std::vector<std::pair<string, string>>& entries) {
    mz_zip_archive zip{};
    check(mz_zip_writer_init_heap(&zip, 0, 0), "Cannot create fixture ZIP");
    for (auto& [name, data] : entries)
        check(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), 0), "Cannot add fixture");
    void* data = nullptr;
    size_t size = 0;
    check(mz_zip_writer_finalize_heap_archive(&zip, &data, &size), "Cannot finalize fixture");
    mz_zip_writer_end(&zip);
    const string raw(static_cast<char*>(data), size);
    mz_free(data);
    write(path, raw);
}

void validateImports(const fs::path& root) {
    const auto archive = root / "bad.zip";
    auto rejected = [&] {
        mustFail([&] { importSessionArchive(archive); });
        check(!fs::exists(root / "bad") && !fs::exists(root / "escape.wav"), "Import left files behind");
    };
    write(archive, "not a ZIP");
    rejected();
    SessionDocument doc;
    const auto empty = serializeSessionDocument(doc).dump();
    auto legacy = serializeSessionDocument(doc);
    legacy["version"] = 1;
    legacy["console"].erase("boardName");
    legacy["console"].erase("boardId");
    const auto older = root / "older.zip";
    makeZip(older, {{"lesson.clsession", legacy.dump()}});
    check(readSessionFile(importSessionArchive(older)).loadedFromLegacy,
          "Import must preserve the processing notice for legacy archives");
    makeZip(archive, {{"a.clsession", empty}, {"b.clsession", empty}});
    rejected();
    auto& track = doc.tracks.emplace_back();
    track.id = 1;
    auto& clip = track.clips.emplace_back();
    for (const auto name : {"Audio/../escape.wav", "Audio/..\\escape.wav", "Audio/AUX.wav",
                            "Audio/other/escape.wav", "outside.wav"}) {
        clip.relativePath = name;
        makeZip(archive, {{"a.clsession", serializeSessionDocument(doc).dump()}, {name, "data"}});
        rejected();
    }
    clip.relativePath = "Audio/lead.wav";
    const auto session = serializeSessionDocument(doc).dump();
    makeZip(archive, {{"a.clsession", session}});
    rejected();
    makeZip(archive, {{"a.clsession", session}, {"Audio/lead.wav", "data"}, {"Audio/LEAD.wav", "data"}});
    rejected();
    clip.absolutePath = pathToUtf8(root / "outside.wav");
    makeZip(archive, {{"a.clsession", serializeSessionDocument(doc).dump()}, {"Audio/lead.wav", "data"}});
    rejected();
    makeZip(archive, {{"a.clsession", session}, {"Audio/lead.wav", "stem-bytes"}});
    auto corrupted = read(archive);
    corrupted.at(corrupted.find("stem-bytes")) = 'x';
    write(archive, corrupted);
    rejected();
    exportSessionArchive({}, {}, archive);
    check(readSessionFile(importSessionArchive(archive)).tracks.empty(), "Empty session failed");
}
} // namespace

int main() {
    try {
        Scratch temp;
        roundTrip(temp.root);
        validateImports(temp.root);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
