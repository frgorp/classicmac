#pragma once

#include "disk_loader.h"
#include "m68k.h"
#include "memory.h"
#include "resource_mgr.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace mac {

// Classic Macintosh Virtual HFS File System + Multi-File Resource Manager Backing.
// Provides a virtual "Macintosh HD" volume (vRefNum = -1) with standard Mac OS 7.5.5
// folders (System Folder, Preferences, Applications, etc.), Working Directory (WD) table,
// File Control Block (FCB) table, FindFolder support, HFS/File Manager traps, and a full
// multi-file Resource Manager search chain.
class MacVFS {
public:
    // Standard Classic Mac OS error codes
    static constexpr int16_t noErr        = 0;
    static constexpr int16_t nsvErr       = -35;
    static constexpr int16_t ioErr        = -36;
    static constexpr int16_t bdNamErr     = -37;
    static constexpr int16_t fnOpnErr     = -38;
    static constexpr int16_t eofErr       = -39;
    static constexpr int16_t posErr       = -40;
    static constexpr int16_t tmfoErr      = -42;
    static constexpr int16_t fnfErr       = -43;
    static constexpr int16_t fLckdErr     = -45;
    static constexpr int16_t fBsyErr      = -47;
    static constexpr int16_t dupFNErr     = -48;
    static constexpr int16_t paramErr     = -50;
    static constexpr int16_t rfNumErr     = -51;
    static constexpr int16_t dirNFErr     = -120;
    static constexpr int16_t tmwdoErr     = -121;
    static constexpr int16_t badMovErr    = -122;
    static constexpr int16_t resNotFound  = -192;
    static constexpr int16_t resFNotFound = -193;
    static constexpr int16_t addResFailed = -194;
    static constexpr int16_t rmvResFailed = -196;
    static constexpr int16_t resAttrErr   = -198;
    static constexpr int16_t mapReadOnly  = -199;

    // Virtual volume & well-known HFS directory / working directory IDs
    static constexpr int16_t DEFAULT_VREFNUM  = -1;
    static constexpr int32_t ROOT_DIR_ID      = 2;
    static constexpr int32_t SYS_DIR_ID       = 10;
    static constexpr int32_t PREFS_DIR_ID     = 11;
    static constexpr int32_t TEMP_DIR_ID      = 12;
    static constexpr int32_t TRASH_DIR_ID     = 13;
    static constexpr int32_t DESKTOP_DIR_ID   = 14;
    static constexpr int32_t FONTS_DIR_ID     = 15;
    static constexpr int32_t EXT_DIR_ID       = 16;
    static constexpr int32_t CTRL_DIR_ID      = 17;
    static constexpr int32_t SYS_FILE_NODE_ID = 18;
    static constexpr int32_t APP_DIR_ID       = 20;

    static constexpr int16_t SYS_WD_REFNUM    = -32767; // Returned by _SysEnvirons (sysVRefNum)
    static constexpr int16_t APP_WD_REFNUM    = -32766; // Default app directory WD
    static constexpr int16_t PREFS_WD_REFNUM  = -32765; // Preferences folder WD
    static constexpr int16_t SYS_RES_REFNUM   = 1;      // Built-in Mac OS 7.5.5 System Resource File
    static constexpr int16_t APP_RES_REFNUM   = 2;      // Launched app's CurMap/ResFile refNum

    struct VfsNode {
        int32_t id = 0;
        int32_t parentId = 0;
        std::string name;
        bool isDir = false;
        uint32_t fileType = 0;
        uint32_t creator = 0;
        uint16_t finderFlags = 0;
        uint32_t createDate = 0xA8B00000u;
        uint32_t modDate = 0xA8B00000u;
        bool locked = false;
        bool userOwned = false; // Created or modified by guest app (eligible for host persistence)
        bool persistDirty = false; // Modified via writeFork/setEOF and awaiting host flush
        std::vector<uint8_t> dataFork;
        std::vector<uint8_t> resFork;
        uint32_t resForkSizeHint = 0; // Fast size hint when resFork bytes aren't materialized yet
    };

    struct WorkingDir {
        int16_t wdRefNum = 0;
        int16_t vRefNum = DEFAULT_VREFNUM;
        int32_t dirID = ROOT_DIR_ID;
        uint32_t procID = 0;
    };

    struct OpenFile {
        int16_t refNum = 0;
        int32_t nodeId = 0;
        bool isResFork = false;
        uint8_t perm = 3;
        uint32_t pos = 0;
    };

    struct OpenResFile {
        int16_t refNum = 0;
        int32_t nodeId = 0;
        ResourceFork fork;
        bool dirty = false;
        uint16_t attrs = 0;
    };

    MacVFS();

    // Reset virtual filesystem to a fresh Macintosh HD with standard folders & WDs
    void reset();

    // Build the authentic Mac OS 7.5.5 built-in System Resource File (refNum = 1):
    // CURS 1..4, PAT# 0 (38 patterns), ICON 0/1/2 (Stop/Note/Caution), STR# -16395, clut 8/4/1.
    static ResourceFork buildSystemResourceFork();

    // Optional host persistence directory for Preferences/saved files (empty = purely in-memory/hermetic)
    void setHostPersistDir(const std::string& dirPath);
    const std::string& hostPersistDir() const { return hostPersistDir_; }
    void flushDirtyNodes(Memory* mem = nullptr);
    uint32_t persistSeq() const { return persistSeq_; }

    // Register the launched 68k application & open its resource fork as APP_RES_REFNUM (2)
    void initApplication(const std::string& appName, const ResourceFork& appRsrc,
                         const std::vector<uint8_t>& appDataFork = {},
                         uint32_t creator = 0);

    // Mount all files/folders from a loaded MountedVolume into targetDirId (default: APP_DIR_ID)
    void mountVolume(const MountedVolume& vol, int32_t targetDirId = APP_DIR_ID);

    // Direct access to the launched application's ResourceFork (refNum == APP_RES_REFNUM)
    ResourceFork* appResourceFork();
    const ResourceFork* appResourceFork() const;

    // Volume & directory inspection
    const std::string& volumeName() const { return volumeName_; }
    int32_t appDirID() const { return appDirID_; }
    int32_t appNodeID() const { return appNodeID_; }
    int16_t curVolRefNum() const { return curVRefNum_; }
    int32_t curDirID() const { return curDirID_; }

    // Folder Manager: FindFolder(vRefNum, folderType, createFolder, &outVRefNum, &outDirID)
    int16_t findFolder(int16_t vRefNum, uint32_t folderType, bool createFolder,
                       int16_t& outVRefNum, int32_t& outDirID);

    // Working Directory helpers
    int16_t openWD(int16_t vRefNum, int32_t dirID, uint32_t procID, int16_t& outWDRefNum);
    int16_t closeWD(int16_t wdRefNum);
    bool resolveWD(int16_t vRefNumOrWD, int16_t& outVRefNum, int32_t& outDirID, uint32_t* outProcID = nullptr) const;

    // Virtual filesystem node operations (case-insensitive Mac path resolution)
    VfsNode* findNodeById(int32_t id);
    const VfsNode* findNodeById(int32_t id) const;
    std::vector<const VfsNode*> listChildren(int32_t parentId) const;
    VfsNode* resolveNode(int16_t vRefNum, int32_t dirID, const std::string& macPath, int16_t* outErr = nullptr);
    const VfsNode* resolveNode(int16_t vRefNum, int32_t dirID, const std::string& macPath, int16_t* outErr = nullptr) const;
    int16_t resolveParentAndName(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                                 int32_t& outParentDirId, std::string& outLeafName) const;
    int16_t createFile(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                       uint32_t fileType = 0, uint32_t creator = 0, int32_t* outFileId = nullptr);
    int16_t createDir(int16_t vRefNum, int32_t dirID, const std::string& macPath, int32_t& outDirID);
    int16_t deleteItem(int16_t vRefNum, int32_t dirID, const std::string& macPath);
    int16_t renameItem(int16_t vRefNum, int32_t dirID, const std::string& oldPath, const std::string& newName);
    // FSpCatMove / PBCatMove: move an item into the directory named by (dstDirID, dstPath)
    int16_t catMove(int16_t vRefNum, int32_t srcDirID, const std::string& srcPath, int32_t dstDirID, const std::string& dstPath);
    // FSpExchangeFiles / PBExchangeFiles: atomically swap two files' data & resource forks (and mod dates);
    // names, catalog/file IDs and Finder info stay put; open data-fork access paths follow the data.
    int16_t exchangeFiles(int16_t vRef1, int32_t dir1, const std::string& path1,
                          int16_t vRef2, int32_t dir2, const std::string& path2);

    // Low-level File Fork I/O (FCB)
    int16_t openFork(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                     bool resFork, uint8_t perm, int16_t& outRefNum);
    int16_t closeFork(int16_t refNum);
    int16_t readFork(int16_t refNum, uint8_t* dst, uint32_t reqCount, uint16_t posMode,
                     int32_t posOffset, uint32_t& outActCount, uint32_t& outNewPos);
    int16_t writeFork(int16_t refNum, const uint8_t* src, uint32_t reqCount, uint16_t posMode,
                      int32_t posOffset, uint32_t& outActCount, uint32_t& outNewPos);
    int16_t getEOF(int16_t refNum, uint32_t& outEOF);
    int16_t setEOF(int16_t refNum, uint32_t newEOF);
    int16_t getFPos(int16_t refNum, uint32_t& outPos);
    int16_t setFPos(int16_t refNum, uint16_t posMode, int32_t posOffset, uint32_t& outNewPos);

    // Multi-File Resource Manager operations
    int16_t openResFile(const std::string& macPath, Memory* mem = nullptr);
    int16_t openRFPerm(const std::string& macPath, int16_t vRefNum, int8_t perm, Memory* mem = nullptr);
    int16_t hOpenResFile(int16_t vRefNum, int32_t dirID, const std::string& macPath, int8_t perm, Memory* mem = nullptr);
    void createResFile(const std::string& macPath, Memory* mem = nullptr);
    void hCreateResFile(int16_t vRefNum, int32_t dirID, const std::string& macPath, Memory* mem = nullptr);
    void useResFile(int16_t refNum, Memory* mem = nullptr);
    int16_t curResFile() const { return curResFile_; }
    const std::vector<OpenResFile>& openResFiles() const { return openResFiles_; }
    int16_t homeResFile(uint32_t handle, Memory* mem = nullptr);
    void closeResFile(int16_t refNum, Memory* mem = nullptr);
    void updateResFile(int16_t refNum, Memory* mem = nullptr);

    uint32_t loadResourceHandle(Memory& mem, uint32_t type, int16_t id,
                                bool oneFileOnly, bool resLoad = true);
    uint32_t loadNamedResourceHandle(Memory& mem, uint32_t type, const std::string& name,
                                     bool oneFileOnly, bool resLoad = true);
    int16_t countResources(uint32_t type, bool oneFileOnly) const;
    uint32_t getIndResourceHandle(Memory& mem, uint32_t type, int16_t index1Based,
                                  bool oneFileOnly, bool resLoad = true);
    int16_t countTypes(bool oneFileOnly) const;
    uint32_t getIndType(int16_t index1Based, bool oneFileOnly) const;

    void addResource(Memory& mem, uint32_t handle, uint32_t type, int16_t id, const std::string& name);
    void changedResource(Memory& mem, uint32_t handle);
    void writeResource(Memory& mem, uint32_t handle);
    void rmveResource(Memory& mem, uint32_t handle);
    void detachResource(Memory& mem, uint32_t handle);
    void releaseResource(Memory& mem, uint32_t handle);
    void loadResource(Memory& mem, uint32_t handle);
    int32_t sizeResource(Memory& mem, uint32_t handle);
    uint16_t getResAttrs(uint32_t handle, Memory* mem = nullptr);
    void setResAttrs(uint32_t handle, uint16_t attrs, Memory* mem = nullptr);
    bool getResInfo(uint32_t handle, int16_t& outId, uint32_t& outType, std::string& outName, Memory* mem = nullptr);
    void setResInfo(uint32_t handle, int16_t newId, const std::string& newName, Memory* mem = nullptr);
    int16_t uniqueID(uint32_t type, bool oneFileOnly) const;
    uint16_t getResFileAttrs(int16_t refNum, Memory* mem = nullptr);
    void setResFileAttrs(int16_t refNum, uint16_t attrs, Memory* mem = nullptr);
    int16_t resError() const { return resErr_; }

    // High-level 68k Trap Dispatchers (ready to call directly from Toolbox!)
    // Handles _Open, _Close, _Read, _Write, _GetVInfo, _Create, _Delete, _OpenRF, _Rename,
    // _GetFileInfo, _SetFileInfo, _GetEOF, _SetEOF, _GetVol, _SetVol, _GetFPos, _SetFPos,
    // _HFSDispatch (OpenWD, CloseWD, CatMove, DirCreate, GetWDInfo, GetFCBInfo, GetCatInfo,
    // SetCatInfo, OpenDF, MakeFSSpec, GetVolParms), etc.
    bool handleOSTrap(uint16_t op, M68kCPU& cpu, Memory& mem);

    // Handles multi-file Resource Manager traps (_OpenResFile, _HOpenResFile, _OpenRFPerm,
    // _CreateResFile, _HCreateResFile, _UseResFile, _CurResFile, _HomeResFile, _CloseResFile,
    // _UpdateResFile, _GetResource, _Get1Resource, _GetNamedResource, _Get1NamedResource,
    // _CountResources, _Count1Resources, _GetIndResource, _Get1IndResource, _CountTypes,
    // _Count1Types, _GetIndType, _Get1IndType, _AddResource, _ChangedResource, _WriteResource,
    // _RmveResource, _DetachResource, _ReleaseResource, _LoadResource, _SizeResource,
    // _GetResAttrs, _SetResAttrs, _GetResInfo, _SetResInfo, _UniqueID, _Unique1ID,
    // _GetResFileAttrs, _SetResFileAttrs, _SetResLoad, _ResError, _GetMaxResourceSize).
    bool handleResourceTrap(uint16_t op, M68kCPU& cpu, Memory& mem, bool& resLoadEnabled);

private:
    std::string volumeName_ = "Macintosh HD";
    std::string hostPersistDir_;

    std::unordered_map<int32_t, VfsNode> nodes_;
    int32_t nextNodeId_ = 100;
    int32_t appDirID_ = APP_DIR_ID;
    int32_t appNodeID_ = 0;

    std::vector<WorkingDir> wds_;
    int16_t nextWdRefNum_ = -32764;
    int16_t curVRefNum_ = APP_WD_REFNUM;
    int32_t curDirID_ = APP_DIR_ID;

    std::vector<OpenFile> openFiles_;
    int16_t nextFileRefNum_ = 10;

    std::vector<OpenResFile> openResFiles_;
    int16_t curResFile_ = APP_RES_REFNUM;
    int16_t resErr_ = noErr;
    uint32_t persistSeq_ = 0;

    void setResErr(int16_t err, Memory* mem);
    int32_t addDirNode(int32_t parentId, const std::string& name, int32_t forcedId = 0);
    VfsNode* findChild(int32_t parentId, const std::string& name);
    const VfsNode* findChild(int32_t parentId, const std::string& name) const;
    int32_t ensureSubdirChain(int32_t baseDirId, const std::string& slashPath, std::string& outLeafName);

    OpenFile* findOpenFile(int16_t refNum);
    const OpenFile* findOpenFile(int16_t refNum) const;
    OpenResFile* findOpenResFile(int16_t refNum);
    const OpenResFile* findOpenResFile(int16_t refNum) const;
    OpenResFile* findOpenResFileByNode(int32_t nodeId);
    int findResFileIndex(int16_t refNum) const;

    uint32_t materializeHandle(Memory& mem, ResourceEntry& entry, bool resLoad);
    void syncHandleToEntry(const Memory& mem, ResourceEntry& entry);
    std::string buildNodeRelDir(int32_t parentId) const;
    void persistNodeIfEnabled(const VfsNode& node);
    void removePersistedNodeIfEnabled(const VfsNode& node);
    void loadPersistedPrefsIfEnabled();
    uint32_t nodeResForkLength(const VfsNode& node) const;

    // HFS ParamBlock sub-handlers
    int16_t handleHFSDispatch(M68kCPU& cpu, Memory& mem, bool isHFS = true);
    int16_t pbOpenWD(uint32_t pb, Memory& mem);
    int16_t pbCloseWD(uint32_t pb, Memory& mem);
    int16_t pbGetWDInfo(uint32_t pb, Memory& mem);
    int16_t pbDirCreate(uint32_t pb, Memory& mem);
    int16_t pbGetFCBInfo(uint32_t pb, Memory& mem);
    int16_t pbGetCatInfo(uint32_t pb, Memory& mem);
    int16_t pbSetCatInfo(uint32_t pb, Memory& mem);
    int16_t pbCatMove(uint32_t pb, Memory& mem);
    int16_t pbCatSearch(uint32_t pb, Memory& mem);
    int16_t pbOpenFork(uint32_t pb, bool isHFS, bool isResFork, Memory& mem);
    int16_t pbGetVolParms(uint32_t pb, Memory& mem);
    int16_t pbMakeFSSpec(uint32_t pb, Memory& mem);
    int16_t pbGetFileInfo(uint32_t pb, bool isHFS, Memory& mem);
    int16_t pbSetFileInfo(uint32_t pb, bool isHFS, Memory& mem);
    int16_t pbGetVInfo(uint32_t pb, bool isHFS, Memory& mem);
    int16_t pbGetVol(uint32_t pb, bool isHFS, Memory& mem);
    int16_t pbSetVol(uint32_t pb, bool isHFS, Memory& mem);
};

} // namespace mac
