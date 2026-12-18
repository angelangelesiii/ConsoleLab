// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_package.hpp"
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <fstream>
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>
#include <set>
#include <stdexcept>

namespace lab {
namespace {

void require(bool ok, const string& message) {
    if (!ok)
        throw std::runtime_error(message);
}

string folded(string name) {
    for (auto& c : name)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return name;
}

// Use the same portable filename rules on all hosts, including Windows device names.
bool portableLeaf(const string& name) {
    if (name.empty() || name.size() > 220 || name.back() == '.' || name.back() == ' ' ||
        name.find_first_of("/\\:*?\"<>|") != string::npos ||
        std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; }))
        return false;
    auto base = folded(name.substr(0, name.find('.')));
    while (!base.empty() && base.back() == ' ')
        base.pop_back();
    return !base.empty() && base != "con" && base != "aux" && base != "nul" && base != "prn" &&
           base != "conin$" && base != "conout$" &&
           !((base.starts_with("com") || base.starts_with("lpt")) &&
             ((base.size() == 4 && base[3] >= '0' && base[3] <= '9') ||
              base.substr(3) == "¹" || base.substr(3) == "²" || base.substr(3) == "³"));
}

bool audioName(const string& name) {
    const auto lower = folded(name);
    return lower.ends_with(".wav") || lower.ends_with(".flac") || lower.ends_with(".mp3");
}

// Own only a directory we just created. Never merge into an existing project.
struct NewFolder {
    fs::path path;
    bool keep = false;

    explicit NewFolder(const fs::path& requested) {
        require(!requested.filename().empty() && requested.filename() != "." &&
                    requested.filename() != "..", "Choose a project folder");
        for (unsigned n = 1; n <= 10000; ++n) {
            path = requested;
            if (n > 1)
                path += " (" + std::to_string(n) + ")";
            std::error_code ec;
            if (fs::create_directory(path, ec))
                return;
            if (ec && ec != std::errc::file_exists)
                throw std::runtime_error("Cannot create folder " + pathToUtf8(path));
        }
        throw std::runtime_error("Choose another project folder");
    }
    ~NewFolder() {
        if (!keep) {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    }
};

string documentName(const fs::path& stem) {
    const auto name = pathToUtf8(stem.filename()) + kSessionExtension;
    return portableLeaf(name) ? name : "Session.clsession";
}

struct Package {
    SessionDocument doc;
    std::map<fs::path, string> files;
};

Package collect(const SessionDocument& doc, const fs::path& sourceSession) {
    auto media = resolveSessionMedia(doc, sourceSession);
    if (!media.missing.empty())
        throw std::runtime_error("Relink missing audio first: " + media.missing.front().displayName);
    Package package{doc, {}};
    std::set<string> names;
    for (auto& track : package.doc.tracks) {
        for (auto& clip : track.clips) {
            const auto key = clipMediaKey(clip);
            if (key.empty() && doc.demo)
                continue; // The built-in example has generated envelopes only.
            require(!key.empty(), "Missing audio path on track " + track.name);
            const auto& source = media.resolved.at(key);
            auto [it, added] = package.files.try_emplace(source);
            if (added) {
                auto name = pathToUtf8(source.filename());
                require(audioName(name), "Unsupported audio file: " + name);
                if (!portableLeaf(name) || !names.insert(folded(name)).second) {
                    const auto ext = pathToUtf8(source.extension());
                    const string base = portableLeaf(name) && name.size() < 200 ? name : "Audio" + ext;
                    unsigned n = 1;
                    do {
                        name = std::to_string(n++) + "-" + base;
                    } while (!names.insert(folded(name)).second);
                }
                it->second = "Audio/" + name;
            }
            clip.relativePath = it->second;
            clip.absolutePath.clear();
        }
    }
    return package;
}

// Limits apply in both directions so every export is also importable. Audio streams
// in chunks. Only the session JSON and ZIP directory need to fit in memory.
constexpr size_t maxStems = 4096;
constexpr size_t maxDocument = 16 * 1024 * 1024;
constexpr uint64_t maxAudio = 16ull * 1024 * 1024 * 1024;

struct Archive {
    mz_zip_archive zip{};
    ~Archive() { mz_zip_end(&zip); }
};

// C++ file streams handle native Unicode filenames. Keep filesystem errors on
// our side of the C callbacks and verify the number of bytes transferred.
struct Input {
    std::ifstream stream;
    mz_uint64 position = 0;

    explicit Input(const fs::path& path) : stream(path, std::ios::binary) {
        require(stream.good(), "Cannot read " + pathToUtf8(path.filename()));
    }
    static size_t read(void* opaque, mz_uint64 offset, void* data, size_t count) {
        auto& in = *static_cast<Input*>(opaque);
        if (offset != in.position) {
            in.stream.clear();
            in.stream.seekg(static_cast<std::streamoff>(offset));
        }
        in.stream.read(static_cast<char*>(data), static_cast<std::streamsize>(count));
        const auto bytes = static_cast<size_t>(in.stream.gcount());
        in.position = offset + bytes;
        return bytes;
    }
};

struct Output {
    std::ofstream stream;
    mz_uint64 position = 0;
    mz_uint64 limit;

    Output(const fs::path& path, mz_uint64 size) : stream(path, std::ios::binary), limit(size) {
        require(stream.good(), "Cannot write " + pathToUtf8(path.filename()));
    }
    static size_t write(void* opaque, mz_uint64 offset, const void* data, size_t count) {
        auto& out = *static_cast<Output*>(opaque);
        if (offset != out.position || count > out.limit - offset)
            return 0;
        out.stream.write(static_cast<const char*>(data), static_cast<std::streamsize>(count));
        out.position += count;
        return out.stream.good() ? count : 0;
    }
    void finish() {
        stream.close();
        require(!stream.fail(), "Could not finish writing the file");
    }
};

struct Entry {
    mz_uint index;
    mz_uint64 size;
};

struct Contents {
    string session;
    Entry document{};
    std::map<string, Entry> stems;
    uint64_t bytes = 0;
};

Contents inspect(mz_zip_archive& zip) {
    const auto count = mz_zip_reader_get_num_files(&zip);
    require(count <= maxStems + 2, "Too many archive entries");
    Contents files;
    std::set<string> names;
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat stat{};
        require(mz_zip_reader_file_stat(&zip, i, &stat) && stat.m_is_supported &&
                    !stat.m_is_encrypted, "Unsupported ZIP entry");
        const string name = stat.m_filename;
        const auto type = (stat.m_external_attr >> 16) & 0170000u;
        require(mz_zip_reader_get_filename(&zip, i, nullptr, 0) == name.size() + 1 &&
                    names.insert(folded(name)).second, "Invalid or duplicate ZIP filename");
        if (stat.m_is_directory && name == "Audio/" && (type == 0 || type == 0040000u))
            continue;
        require(!stat.m_is_directory && (type == 0 || type == 0100000u),
                "Only regular files are allowed in a session archive");
        if (name.ends_with(kSessionExtension) && portableLeaf(name)) {
            require(files.session.empty(), "Archive contains multiple sessions");
            require(stat.m_uncomp_size && stat.m_uncomp_size <= maxDocument, "Invalid session size");
            files.session = name;
            files.document = {i, stat.m_uncomp_size};
        } else {
            require(name.starts_with("Audio/") && portableLeaf(name.substr(6)) && audioName(name),
                    "Unexpected file in session archive");
            require(files.stems.size() < maxStems && stat.m_uncomp_size <= maxAudio - files.bytes,
                    "Session archive exceeds the audio limit");
            files.bytes += stat.m_uncomp_size;
            files.stems.emplace(name, Entry{i, stat.m_uncomp_size});
        }
    }
    require(!files.session.empty(), "No ConsoleLab session in this archive");
    return files;
}

void validateReferences(const SessionDocument& doc, const Contents& files) {
    std::set<string> referenced;
    for (const auto& track : doc.tracks) {
        for (const auto& clip : track.clips) {
            if (doc.demo && clipMediaKey(clip).empty())
                continue;
            require(clip.absolutePath.empty() && files.stems.contains(clip.relativePath),
                    "Archive contains missing or external audio references");
            referenced.insert(clip.relativePath);
        }
    }
    require(referenced.size() == files.stems.size(), "Archive contains unreferenced audio");
}

} // namespace

fs::path saveSessionBundle(const SessionDocument& doc, const fs::path& sourceSession,
                           const fs::path& destinationFolder) {
    const auto package = collect(doc, sourceSession);
    NewFolder folder(destinationFolder);
    fs::create_directory(folder.path / "Audio");
    for (const auto& [source, name] : package.files)
        fs::copy_file(source, folder.path / utf8ToPath(name));
    const auto file = folder.path / utf8ToPath(documentName(destinationFolder));
    writeSessionFile(file, package.doc);
    folder.keep = true;
    return file;
}

void exportSessionArchive(const SessionDocument& doc, const fs::path& sourceSession,
                          const fs::path& archive) {
    require(folded(pathToUtf8(archive.extension())) == ".zip", "Choose a .zip file");
    const auto package = collect(doc, sourceSession);
    const string json = serializeSessionDocument(package.doc).dump(2) + "\n";
    require(package.files.size() <= maxStems && json.size() <= maxDocument,
            "Session is too large to archive");
    uint64_t bytes = 0;
    for (const auto& file : package.files) {
        const auto size = fs::file_size(file.first);
        require(size <= maxAudio - bytes, "Audio exceeds the 16 GiB archive limit");
        bytes += size;
    }
    NewFolder staging(archive.parent_path() / ".ConsoleLab-export");
    const auto temp = staging.path / "session.zip";
    Output output(temp, UINT64_MAX);
    Archive writer;
    auto& zip = writer.zip;
    zip.m_pIO_opaque = &output;
    zip.m_pWrite = Output::write;
    // Leave room for headers and compression overhead before reaching the ZIP32 ceiling.
    const mz_uint flags = bytes > 3ull * 1024 * 1024 * 1024 ? MZ_ZIP_FLAG_WRITE_ZIP64 : 0;
    require(mz_zip_writer_init_v2(&zip, 0, flags) &&
                mz_zip_writer_add_mem(&zip, documentName(archive.stem()).c_str(), json.data(),
                                      json.size(), MZ_BEST_SPEED), "Cannot create session ZIP");
    const auto timestamp = std::time(nullptr);
    for (const auto& [source, name] : package.files) {
        const auto size = fs::file_size(source);
        require(size <= bytes, "Audio changed during export");
        bytes -= size;
        Input audio(source);
        const mz_uint level = folded(name).ends_with(".wav") ? MZ_BEST_SPEED : MZ_NO_COMPRESSION;
        const auto added = mz_zip_writer_add_read_buf_callback(
            &zip, name.c_str(), Input::read, &audio, size, &timestamp, nullptr, 0, level,
            nullptr, 0, nullptr, 0);
        require(added && !audio.stream.bad() && audio.position == size, "Cannot archive " + name);
    }
    require(!bytes && mz_zip_writer_finalize_archive(&zip), "Cannot finish session ZIP");
    output.finish();
    fs::rename(temp, archive);
}

fs::path importSessionArchive(const fs::path& archive) {
    Input input(archive);
    Archive reader;
    auto& zip = reader.zip;
    zip.m_pIO_opaque = &input;
    zip.m_pRead = Input::read;
    // Bound allocations while parsing the central directory, before we know the entry count.
    zip.m_pAlloc = [](void*, size_t n, size_t size) -> void* {
        return size && n <= maxDocument / size ? std::malloc(n * size) : nullptr;
    };
    zip.m_pRealloc = [](void*, void* p, size_t n, size_t size) -> void* {
        return size && n <= maxDocument / size ? std::realloc(p, n * size) : nullptr;
    };
    zip.m_pFree = [](void*, void* p) { std::free(p); };
    require(mz_zip_reader_init(&zip, fs::file_size(archive), MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY),
            "Cannot read session ZIP");
    const auto files = inspect(zip);
    string json(static_cast<size_t>(files.document.size), '\0');
    require(mz_zip_reader_extract_to_mem(&zip, files.document.index, json.data(), json.size(), 0),
            "Damaged session in ZIP");
    const auto doc = deserializeSessionDocument(Json::parse(json));
    validateReferences(doc, files);

    NewFolder folder(archive.parent_path() / archive.stem());
    require(fs::space(folder.path).available >= files.bytes + json.size(), "Insufficient free space");
    fs::create_directory(folder.path / "Audio");
    for (const auto& [name, entry] : files.stems) {
        const auto path = folder.path / utf8ToPath(name);
        require(!fs::exists(path), "Conflicting audio filenames");
        Output file(path, entry.size);
        require(mz_zip_reader_extract_to_callback(&zip, entry.index, Output::write, &file, 0) &&
                    file.position == entry.size, "Damaged audio or write error: " + name);
        file.finish();
    }
    const auto file = folder.path / utf8ToPath(files.session);
    // Preserve the validated document's original version until the normal
    // session loader has displayed any migration notice and the user saves.
    Output session(file, json.size());
    require(Output::write(&session, 0, json.data(), json.size()) == json.size(),
            "Could not extract session document");
    session.finish();
    folder.keep = true;
    return file;
}

} // namespace lab
