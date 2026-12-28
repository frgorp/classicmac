#pragma once

#include "disk_loader.h"
#include <string>

namespace mac {

// Host-directory-backed persistent Classic Mac volume storage.
// Binds a host directory on Linux/Windows as a mounted Classic Mac volume:
//   - Persists file Data Forks as regular host files
//   - Persists Resource Forks in matching "<name>.rsrc" sidecars
//   - Persists Mac Type/Creator and Executable (+x) flags in ".classicmac_meta.ini"
//     (and mirrors the POSIX executable bit on Linux/Unix hosts!)
class HostVolume {
public:
    static constexpr const char* kMetaFilename = ".classicmac_meta.ini";

    // Mount (and create if needed) a host directory as a persistent MountedVolume.
    static bool mountDirectory(const std::string& dirPath, const std::string& volumeName,
                               MountedVolume& outVol, std::string& errorMsg);

    // Re-scan an already mounted host-backed volume from disk.
    static bool refresh(MountedVolume& vol, std::string& errorMsg);

    // Lightweight change check: only re-scans if files were added, removed, or modified on host.
    // Returns true if the volume contents changed.
    static bool refreshIfChanged(MountedVolume& vol, std::string& errorMsg);

    // Compute lightweight directory fingerprint (names + sizes + modification times).
    static uint64_t computeFingerprint(const std::string& dirPath);

    // Toggle/set the executable bit on a file inside a mounted volume (persists to
    // .classicmac_meta.ini and POSIX +x permissions when vol.isHostBacked is true).
    static bool setExecutable(MountedVolume& vol, size_t fileIdx, bool executable, std::string& errorMsg);

    // Persist a MacFileRecord (Data Fork, optional Resource Fork, Type/Creator, Executable bit)
    // into a host-backed volume directory, then refresh the volume listing.
    static bool saveFile(MountedVolume& vol, const MacFileRecord& file, std::string& errorMsg);

    // Overwrite a text file directly on host storage (e.g. SimpleText Save).
    static bool writeTextFile(const std::string& hostFilePath, const std::string& text, std::string& errorMsg);
};

} // namespace mac
