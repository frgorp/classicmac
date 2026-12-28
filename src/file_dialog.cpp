#include "file_dialog.h"
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#else
#include <cstdio>
#include <unistd.h>
#endif

namespace mac {

#ifdef _WIN32

static std::string buildWinFilter(const std::string& label, const std::string& patternsSpaceSep) {
    // Convert "*.bin *.dsk" -> "*.bin;*.dsk"
    std::string semi = patternsSpaceSep;
    for (char& c : semi) if (c == ' ') c = ';';
    std::string f = label;
    f.push_back('\0');
    f += semi;
    f.push_back('\0');
    f += "All Files (*.*)";
    f.push_back('\0');
    f += "*.*";
    f.push_back('\0');
    f.push_back('\0');
    return f;
}

FileDialogResult nativeOpenFileDialog(const std::string& title,
                                      const std::string& filterLabel,
                                      const std::string& patternsSpaceSep) {
    FileDialogResult res;
    res.nativeAvailable = true;
    char fileBuf[4096] = {};
    std::string filter = buildWinFilter(filterLabel, patternsSpaceSep);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = sizeof(fileBuf);
    ofn.lpstrTitle = title.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&ofn)) {
        res.accepted = true;
        res.path = fileBuf;
    }
    return res;
}

FileDialogResult nativeSaveFileDialog(const std::string& title,
                                      const std::string& defaultFileName,
                                      const std::string& filterLabel,
                                      const std::string& patternsSpaceSep) {
    FileDialogResult res;
    res.nativeAvailable = true;
    char fileBuf[4096] = {};
    std::strncpy(fileBuf, defaultFileName.c_str(), sizeof(fileBuf) - 1);
    std::string filter = buildWinFilter(filterLabel, patternsSpaceSep);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = sizeof(fileBuf);
    ofn.lpstrTitle = title.c_str();
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (GetSaveFileNameA(&ofn)) {
        res.accepted = true;
        res.path = fileBuf;
    }
    return res;
}

FileDialogResult nativeSelectFolderDialog(const std::string& title) {
    FileDialogResult res;
    res.nativeAvailable = true;
    BROWSEINFOA bi{};
    char dispBuf[MAX_PATH] = {};
    bi.pszDisplayName = dispBuf;
    bi.lpszTitle = title.c_str();
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderA(&bi);
    if (pidl) {
        char pathBuf[MAX_PATH] = {};
        if (SHGetPathFromIDListA(pidl, pathBuf)) {
            res.accepted = true;
            res.path = pathBuf;
        }
        CoTaskMemFree(pidl);
    }
    return res;
}

#else

static bool hasExe(const char* p) {
    return access(p, X_OK) == 0;
}

static std::string shellQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

static FileDialogResult runCommandDialog(const std::string& cmd) {
    FileDialogResult res;
    res.nativeAvailable = true;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return res;
    char buf[4096];
    std::string out;
    while (std::fgets(buf, sizeof(buf), pipe)) out += buf;
    int rc = pclose(pipe);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    if (rc == 0 && !out.empty()) {
        res.accepted = true;
        res.path = out;
    }
    return res;
}

FileDialogResult nativeOpenFileDialog(const std::string& title,
                                      const std::string& filterLabel,
                                      const std::string& patternsSpaceSep) {
    if (hasExe("/usr/bin/zenity")) {
        std::string cmd = "/usr/bin/zenity --file-selection --title=" + shellQuote(title) +
                          " --file-filter=" + shellQuote(filterLabel + " | " + patternsSpaceSep) +
                          " --file-filter='All Files | *' 2>/dev/null";
        return runCommandDialog(cmd);
    }
    if (hasExe("/usr/bin/kdialog")) {
        std::string cmd = "/usr/bin/kdialog --title " + shellQuote(title) +
                          " --getopenfilename . " + shellQuote(patternsSpaceSep) + " 2>/dev/null";
        return runCommandDialog(cmd);
    }
    return {false, false, ""};
}

FileDialogResult nativeSaveFileDialog(const std::string& title,
                                      const std::string& defaultFileName,
                                      const std::string& filterLabel,
                                      const std::string& patternsSpaceSep) {
    (void)filterLabel;
    if (hasExe("/usr/bin/zenity")) {
        std::string cmd = "/usr/bin/zenity --file-selection --save --confirm-overwrite --title=" +
                          shellQuote(title) + " --filename=" + shellQuote(defaultFileName) + " 2>/dev/null";
        return runCommandDialog(cmd);
    }
    if (hasExe("/usr/bin/kdialog")) {
        std::string cmd = "/usr/bin/kdialog --title " + shellQuote(title) +
                          " --getsavefilename " + shellQuote(defaultFileName) + " " +
                          shellQuote(patternsSpaceSep) + " 2>/dev/null";
        return runCommandDialog(cmd);
    }
    return {false, false, ""};
}

FileDialogResult nativeSelectFolderDialog(const std::string& title) {
    if (hasExe("/usr/bin/zenity")) {
        std::string cmd = "/usr/bin/zenity --file-selection --directory --title=" +
                          shellQuote(title) + " 2>/dev/null";
        return runCommandDialog(cmd);
    }
    if (hasExe("/usr/bin/kdialog")) {
        std::string cmd = "/usr/bin/kdialog --title " + shellQuote(title) +
                          " --getexistingdirectory . 2>/dev/null";
        return runCommandDialog(cmd);
    }
    return {false, false, ""};
}

#endif

} // namespace mac
