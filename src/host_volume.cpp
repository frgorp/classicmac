#include "host_volume.h"
#include "resource_mgr.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace mac {
namespace {

struct FileMeta {
    bool hasExecutable = false;
    bool executable = false;
    uint32_t fileType = 0;
    uint32_t creator = 0;
};

static std::string trimWS(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

static std::string toLowerCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static bool hasSuffixCI(const std::string& s, const char* suf) {
    std::string ls = toLowerCopy(s);
    std::string lf = toLowerCopy(suf);
    if (ls.size() < lf.size()) return false;
    return ls.compare(ls.size() - lf.size(), lf.size(), lf) == 0;
}

static std::string sanitizeHostFilename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        } else if (static_cast<unsigned char>(c) >= 32) {
            out.push_back(c);
        }
    }
    if (out.empty() || out == "." || out == "..") out = "Untitled";
    return out;
}

static std::map<std::string, FileMeta> loadMetaMap(const fs::path& dir) {
    std::map<std::string, FileMeta> map;
    std::ifstream in(dir / HostVolume::kMetaFilename);
    if (!in) return map;

    std::string line, currentFile;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string t = trimWS(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        if (t.front() == '[' && t.back() == ']') {
            std::string sec = t.substr(1, t.size() - 2);
            if (sec.rfind("file:", 0) == 0) currentFile = sec.substr(5);
            else currentFile.clear();
            continue;
        }
        if (currentFile.empty()) continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = toLowerCopy(trimWS(t.substr(0, eq)));
        std::string v = trimWS(t.substr(eq + 1));
        auto& m = map[currentFile];
        if (k == "executable") {
            std::string lv = toLowerCopy(v);
            m.hasExecutable = true;
            m.executable = (lv == "1" || lv == "true" || lv == "yes");
        } else if (k == "type" && v.size() == 4) {
            m.fileType = fourCC(v.c_str());
        } else if (k == "creator" && v.size() == 4) {
            m.creator = fourCC(v.c_str());
        }
    }
    return map;
}

static bool saveMetaMap(const fs::path& dir, const std::map<std::string, FileMeta>& map) {
    std::ofstream out(dir / HostVolume::kMetaFilename, std::ios::trunc);
    if (!out) return false;
    out << "# ClassicMac Host Volume Metadata (Type, Creator, Executable bit)\n";
    for (const auto& kv : map) {
        const auto& m = kv.second;
        out << "\n[file:" << kv.first << "]\n";
        out << "executable = " << (m.executable ? "true" : "false") << "\n";
        if (m.fileType != 0) out << "type = " << fourCCToString(m.fileType) << "\n";
        if (m.creator != 0)  out << "creator = " << fourCCToString(m.creator) << "\n";
    }
    return out.good();
}

static bool readAllBytes(const fs::path& p, std::vector<uint8_t>& out, size_t maxBytes = 32u * 1024u * 1024u) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    std::streamoff sz = in.tellg();
    if (sz < 0 || static_cast<size_t>(sz) > maxBytes) return false;
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(sz));
    if (sz > 0) in.read(reinterpret_cast<char*>(out.data()), sz);
    return in.good() || in.eof();
}

static bool isHiddenSegment(const fs::path& rel) {
    for (const auto& part : rel) {
        std::string s = part.string();
        if (!s.empty() && s[0] == '.') return true;
    }
    return false;
}

} // namespace

uint64_t HostVolume::computeFingerprint(const std::string& dirPath) {
    uint64_t h = 14695981039346656037ull;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    std::error_code ec;
    fs::path dir(dirPath);
    if (!fs::is_directory(dir, ec)) return 0;

    std::vector<std::pair<std::string, uint64_t>> items;
    auto opts = fs::directory_options::skip_permission_denied;
    for (auto it = fs::recursive_directory_iterator(dir, opts, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() > 4) { it.disable_recursion_pending(); continue; }
        fs::path rel = it->path().lexically_relative(dir);
        if (isHiddenSegment(rel)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        std::string relStr = rel.generic_string();
        uint64_t sz = it->file_size(ec);
        auto wt = it->last_write_time(ec);
        uint64_t ts = static_cast<uint64_t>(wt.time_since_epoch().count());
        items.push_back({relStr, (sz << 1) ^ ts});
    }
    std::sort(items.begin(), items.end());
    mix(items.size());
    for (const auto& kv : items) {
        for (unsigned char c : kv.first) mix(c);
        mix(kv.second);
    }
    return h;
}

bool HostVolume::refreshIfChanged(MountedVolume& vol, std::string& errorMsg) {
    if (!vol.isHostBacked || vol.hostDir.empty()) return false;
    uint64_t fp = computeFingerprint(vol.hostDir);
    if (fp == vol.hostFingerprint) return false;
    return refresh(vol, errorMsg);
}

bool HostVolume::mountDirectory(const std::string& dirPath, const std::string& volumeName,
                                MountedVolume& outVol, std::string& errorMsg) {
    if (dirPath.empty()) {
        errorMsg = "Host volume directory path is empty.";
        return false;
    }

    std::error_code ec;
    fs::path p(dirPath);
    if (!fs::exists(p, ec)) {
        if (!fs::create_directories(p, ec) || ec) {
            errorMsg = "Could not create host volume directory: " + dirPath;
            return false;
        }
    }
    if (!fs::is_directory(p, ec)) {
        errorMsg = "Path is not a directory: " + dirPath;
        return false;
    }

    fs::path canonical = fs::weakly_canonical(p, ec);
    if (ec) canonical = p;

    outVol = MountedVolume{};
    outVol.isHostBacked = true;
    outVol.hostDir = canonical.string();
    outVol.sourcePath = outVol.hostDir;
    outVol.format = "Host Folder";
    if (!volumeName.empty()) {
        outVol.name = volumeName;
    } else {
        std::string leaf = canonical.filename().string();
        outVol.name = leaf.empty() ? "Shared HD" : leaf;
    }

    return refresh(outVol, errorMsg);
}

bool HostVolume::refresh(MountedVolume& vol, std::string& errorMsg) {
    if (!vol.isHostBacked || vol.hostDir.empty()) {
        errorMsg = "Volume is not backed by a host directory.";
        return false;
    }

    std::error_code ec;
    fs::path dir(vol.hostDir);
    if (!fs::is_directory(dir, ec)) {
        errorMsg = "Host volume directory no longer exists: " + vol.hostDir;
        return false;
    }

    auto metaMap = loadMetaMap(dir);

    // Collect regular files recursively (up to depth 4, skipping hidden '.' dirs/files) sorted by relative path
    struct FoundFile {
        fs::path fullPath;
        std::string relName;
    };
    std::vector<FoundFile> entries;
    auto opts = fs::directory_options::skip_permission_denied;
    for (auto it = fs::recursive_directory_iterator(dir, opts, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() > 4) { it.disable_recursion_pending(); continue; }
        fs::path rel = it->path().lexically_relative(dir);
        if (isHiddenSegment(rel)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        std::string relName = rel.generic_string();
        if (relName == kMetaFilename) continue;
        // Skip sidecar "<base>.rsrc" if sibling "<base>" exists (it gets attached as Resource Fork!)
        if (hasSuffixCI(relName, ".rsrc") && relName.size() > 5) {
            fs::path sibling = it->path().parent_path() / it->path().stem();
            if (fs::exists(sibling, ec)) continue;
        }
        entries.push_back({it->path(), relName});
    }

    std::sort(entries.begin(), entries.end(), [](const FoundFile& a, const FoundFile& b) {
        return toLowerCopy(a.relName) < toLowerCopy(b.relName);
    });

    vol.files.clear();
    vol.totalBytes = 0;

    for (const auto& entry : entries) {
        const std::string& fname = entry.relName;
        MacFileRecord f;
        f.name = fname;
        f.hostPath = entry.fullPath.string();

        readAllBytes(entry.fullPath, f.dataFork);

        // Attach matching "<path>.rsrc" sidecar if present
        fs::path sidecar = entry.fullPath;
        sidecar += ".rsrc";
        if (fs::exists(sidecar, ec) && fs::is_regular_file(sidecar, ec)) {
            readAllBytes(sidecar, f.resourceFork);
        }

        // Determine default type/creator & executable status
        bool isRsrcCode = false;
        if (!f.resourceFork.empty()) {
            ResourceFork rf;
            if (rf.parse(f.resourceFork) && rf.find(fourCC("CODE"), 0)) isRsrcCode = true;
        } else if (hasSuffixCI(fname, ".rsrc") && !f.dataFork.empty()) {
            ResourceFork rf;
            if (rf.parse(f.dataFork) && rf.find(fourCC("CODE"), 0)) {
                isRsrcCode = true;
                f.resourceFork = f.dataFork;
            }
        }

        if (isRsrcCode) {
            f.fileType = fourCC("APPL");
            f.creator = fourCC("CMAC");
            f.executable = true;
        } else if (hasSuffixCI(fname, ".sit") || hasSuffixCI(fname, ".sea")) {
            f.fileType = fourCC("SIT!");
            f.creator = fourCC("SIT!");
        } else if (hasSuffixCI(fname, ".hqx")) {
            f.fileType = fourCC("TEXT");
            f.creator = fourCC("BNHQ");
        } else {
            f.fileType = fourCC("TEXT");
            f.creator = fourCC("ttxt");
        }

#ifndef _WIN32
        // On POSIX hosts, respect host execute permission bit as default hint
        auto status = fs::status(entry.fullPath, ec);
        if (!ec && (status.permissions() & fs::perms::owner_exec) != fs::perms::none) {
            f.executable = true;
            f.fileType = fourCC("APPL");
        }
#endif

        // Override with persisted metadata from .classicmac_meta.ini if present
        auto it = metaMap.find(fname);
        if (it != metaMap.end()) {
            if (it->second.fileType != 0) f.fileType = it->second.fileType;
            if (it->second.creator != 0) f.creator = it->second.creator;
            if (it->second.hasExecutable) {
                f.executable = it->second.executable;
                if (f.executable) f.fileType = fourCC("APPL");
            }
        }

        vol.totalBytes += static_cast<uint32_t>(f.dataFork.size() + f.resourceFork.size());
        vol.files.push_back(std::move(f));
    }
    vol.hostFingerprint = computeFingerprint(vol.hostDir);
    return true;
}

bool HostVolume::setExecutable(MountedVolume& vol, size_t fileIdx, bool executable, std::string& errorMsg) {
    if (fileIdx >= vol.files.size()) {
        errorMsg = "Invalid file index.";
        return false;
    }

    MacFileRecord& f = vol.files[fileIdx];
    if (executable) {
        if (f.fileType != fourCC("APPL") && f.fileType != 0) f.prevFileType = f.fileType;
        f.executable = true;
        f.fileType = fourCC("APPL");
        if (f.creator == 0) f.creator = fourCC("CMAC");
    } else {
        f.executable = false;
        f.fileType = (f.prevFileType != 0 && f.prevFileType != fourCC("APPL")) ? f.prevFileType : fourCC("TEXT");
    }

    if (vol.isHostBacked && !vol.hostDir.empty()) {
        fs::path dir(vol.hostDir);
        auto metaMap = loadMetaMap(dir);
        FileMeta& m = metaMap[f.name];
        m.hasExecutable = true;
        m.executable = f.executable;
        m.fileType = f.fileType;
        m.creator = f.creator;
        if (!saveMetaMap(dir, metaMap)) {
            errorMsg = "Could not write metadata to " + (dir / kMetaFilename).string();
            return false;
        }
#ifndef _WIN32
        if (!f.hostPath.empty()) {
            std::error_code ec;
            auto execBits = fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec;
            fs::permissions(fs::path(f.hostPath), execBits,
                            executable ? fs::perm_options::add : fs::perm_options::remove, ec);
        }
#endif
    }
    return true;
}

bool HostVolume::saveFile(MountedVolume& vol, const MacFileRecord& file, std::string& errorMsg) {
    if (!vol.isHostBacked || vol.hostDir.empty()) {
        errorMsg = "Target volume is not backed by a host directory.";
        return false;
    }

    fs::path dir(vol.hostDir);
    fs::path relPath;
    std::string metaKey;
    {
        std::string cur;
        auto pushSeg = [&](const std::string& rawSeg) {
            if (rawSeg.empty() || rawSeg == "." || rawSeg == "..") return;
            std::string clean = sanitizeHostFilename(rawSeg);
            if (!metaKey.empty()) metaKey.push_back('/');
            metaKey += clean;
            relPath /= clean;
        };
        for (char c : file.name) {
            if (c == '/' || c == '\\') {
                pushSeg(cur);
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
        pushSeg(cur);
        if (metaKey.empty()) {
            metaKey = "Untitled";
            relPath = "Untitled";
        }
    }
    fs::path dataPath = dir / relPath;
    if (dataPath.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(dataPath.parent_path(), ec);
    }
    {
        std::ofstream out(dataPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            errorMsg = "Could not write file: " + dataPath.string();
            return false;
        }
        if (!file.dataFork.empty()) {
            out.write(reinterpret_cast<const char*>(file.dataFork.data()),
                      static_cast<std::streamsize>(file.dataFork.size()));
        }
        if (!out.good()) {
            errorMsg = "Failed writing file data: " + dataPath.string();
            return false;
        }
    }

    if (!file.resourceFork.empty()) {
        fs::path rsrcPath = dataPath;
        rsrcPath += ".rsrc";
        std::ofstream out(rsrcPath, std::ios::binary | std::ios::trunc);
        if (out) {
            out.write(reinterpret_cast<const char*>(file.resourceFork.data()),
                      static_cast<std::streamsize>(file.resourceFork.size()));
        }
    }

    auto metaMap = loadMetaMap(dir);
    FileMeta& m = metaMap[metaKey];
    m.hasExecutable = true;
    m.executable = file.executable || (file.fileType == fourCC("APPL"));
    m.fileType = file.fileType ? file.fileType : (m.executable ? fourCC("APPL") : fourCC("TEXT"));
    m.creator = file.creator ? file.creator : fourCC("CMAC");
    saveMetaMap(dir, metaMap);

#ifndef _WIN32
    if (m.executable) {
        std::error_code ec;
        fs::permissions(dataPath, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                        fs::perm_options::add, ec);
    }
#endif

    return refresh(vol, errorMsg);
}

bool HostVolume::writeTextFile(const std::string& hostFilePath, const std::string& text, std::string& errorMsg) {
    if (hostFilePath.empty()) {
        errorMsg = "No host file path associated with document.";
        return false;
    }
    std::ofstream out(hostFilePath, std::ios::binary | std::ios::trunc);
    if (!out) {
        errorMsg = "Cannot write to " + hostFilePath;
        return false;
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out.good()) {
        errorMsg = "Write error for " + hostFilePath;
        return false;
    }
    return true;
}

} // namespace mac
