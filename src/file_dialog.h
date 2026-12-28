#pragma once

#include <string>

namespace mac {

// Cross-platform lightweight native file dialog helper:
//   - Windows: Win32 GetOpenFileNameA / GetSaveFileNameA (comdlg32, zero external deps)
//   - Linux:   zenity or kdialog if installed; returns false in `nativeAvailable` if neither exists
//              so the caller can smoothly fall back to an in-app ImGui file picker!
struct FileDialogResult {
    bool nativeAvailable = false;
    bool accepted = false;
    std::string path;
};

FileDialogResult nativeOpenFileDialog(const std::string& title,
                                      const std::string& filterLabel,
                                      const std::string& patternsSpaceSep);

FileDialogResult nativeSaveFileDialog(const std::string& title,
                                      const std::string& defaultFileName,
                                      const std::string& filterLabel,
                                      const std::string& patternsSpaceSep);

FileDialogResult nativeSelectFolderDialog(const std::string& title);

} // namespace mac
