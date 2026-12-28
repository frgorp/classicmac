#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace mac {

// User-configurable persistent emulator settings stored in classicmac.ini
struct EmulatorConfig {
    // [display]
    bool colorMode = true;
    bool hiResMode = true;
    bool force640x480 = false;
    int display_width = 1024;
    int display_height = 684;
    bool auto_fit_resolution = true;
    bool immersive_mode = false;
    int scale = 2;
    bool dynamicScale = true;
    bool sharpScale = true;
    bool smoothFilter = false;
    bool bezel = true;
    std::string phosphor = "classic_crt"; // "classic_crt" | "pure_bw" | "warm_paper"
    int desktopPattern = 2;
    std::string customPatternHex;         // Optional 16-hex-char 8x8 custom desktop pattern bitmask
    int customPatternFg = 2;              // Classic Mac palette index (0..7) for custom pattern foreground
    int customPatternBg = 1;              // Classic Mac palette index (0..7) for custom pattern background
    bool crtPreset = false;
    bool scanlines = false;
    std::string customShaderFile;

    // [extensions]
    std::string disabled_extensions;      // Comma-separated disabled System Extension / Control Strip Module IDs

    // [views] (Mac OS 7.5.5 Views Control Panel)
    bool view_show_size = true;
    bool view_show_kind = true;
    bool view_show_label = true;
    bool view_show_date = false;
    bool view_snap_to_grid = false;
    bool view_small_icons = false;
    bool view_calc_folder_sizes = false;

    // [datetime] (Mac OS 7.5.5 Date & Time Control Panel + Menu Bar Clock)
    bool clock_24h = false;
    bool show_seconds = false;
    bool show_day_of_week = false;
    bool flash_separators = false;

    // [bookmarks] (Embedded MacWeb 7.5 Bookmarks: {title, url})
    std::vector<std::pair<std::string, std::string>> bookmarks;

    // [screensaver] (Classic Mac Screen Saver: "paper_planes" | "starfield" | "bouncing_macs")
    std::string screensaver_mode = "paper_planes";
    int screensaver_timeout_min = 0; // 0 = Never (manual Special -> Start Screen Saver only)

    // [macweb] (Embedded MacWeb 7.5 preferences)
    bool prefer_dark_mode = false;   // prefers-color-scheme: dark

    // [general] (Mac OS 7.5.5 General Controls)
    int menu_blink = 1;                  // 0 = Off, 1..3 blinks
    int caret_blink = 1;                 // 0 = Slow, 1 = Medium, 2 = Fast
    bool show_launcher_at_startup = false;
    bool protectSystemFolder = false;
    bool protectAppsFolder = false;
    bool warnImproperShutdown = false;
    bool showDesktopInBackground = true;

    // [input] (Mouse & Keyboard control panel)
    int double_click_speed = 1;          // 0 = Slow, 1 = Medium, 2 = Fast
    int key_repeat_rate = 1;             // 0 = Slow, 1 = Medium, 2 = Fast
    int key_repeat_delay = 1;            // 0 = Long, 1 = Medium, 2 = Short

    // [cpu]
    bool turboSpeed = true;
    std::string cpuArch = "auto"; // "auto" | "ppc" | "68k"

    // [audio]
    bool muteAudio = false;
    float volume = 0.80f;
    int alertVolume = 6;                // Classic Mac OS 7.5.5 Alert Volume (0..7)
    std::string alertSound = "sosumi";  // "simple_beep" | "sosumi" | "quack" | "wild_eep" | "droplet"

    // [boot]
    bool fastBoot = false;

    // [storage]
    std::string hostVolumeDir;              // Host directory bound as a persistent Classic Mac volume
    std::string hostVolumeName = "Shared HD";

    // [network] (Chooser, AppleTalk & Open Transport TCP/IP identity)
    std::string userName = "Macintosh User";
    bool appleTalkActive = true;
    std::string chooserDriver = "LaserWriter 8";
    std::string chooserDevice = "LaserWriter Pro 630";
    std::string tcpConnectVia = "Ethernet";          // "Ethernet" | "PPP"
    std::string tcpConfigure = "Using DHCP Server";  // "Using DHCP Server" | "Manually"
    std::string tcpIpAddress = "192.168.1.42";
    std::string tcpSubnetMask = "255.255.255.0";
    std::string tcpRouter = "192.168.1.1";
    std::string tcpNameServers = "192.168.1.1";

    // [labels] (Mac OS 7.5.5 Labels control panel)
    std::array<std::string, 7> labelNames = {
        "Essential", "Hot", "In Progress", "Cool", "Personal", "Project 1", "Project 2"
    };
    std::array<uint8_t, 7> labelColorIdx = {0, 1, 2, 3, 4, 5, 6};

    // [recent] (Recent files / documents, max 8)
    std::vector<std::string> recentFiles;

    // [numbers] (Mac OS 7.5.5 Numbers control panel)
    std::string numFormatRegion = "U.S."; // "U.S." | "U.K." | "France" | "Germany" | "Japan" | "Custom"
    char numDecimalSep = '.';
    char numThousandsSep = ',';
    std::string numCurrencySym = "$";
    bool numCurrencyPrefix = true;
    bool numMetricUnits = false;

    // [startup] (Mac OS 7.5.5 Startup Items auto-launched on normal boot)
    std::vector<std::string> startupItems;

    // [sound] (Alert Sound name matching Monitors & Sound / SimpleSound)
    std::string alertSoundName = "Sosumi";

    // [appearance] (Mac OS 7.5.5 Color control panel & WindowShade click sound)
    std::string highlightColorName = "Sky Blue"; // "Sky Blue" | "Lavender" | "Gold" | "Mint" | "Rose" | "Graphite"
    std::string windowColorName = "Platinum";    // "Platinum" | "Classic Blue" | "Sage" | "Warm Gold" | "Lilac"
    bool windowShadeSound = true;

    // [desktop] (Mac OS 7.5.5 Desktop Patterns & Pictures, Snap to Grid & Empty Trash warning)
    std::string patternPreset = "Classic Blue";
    std::string wallpaper;                // "" / "none" | built-in ID | host image path
    std::string wallpaperMode = "fill";   // "fill" | "fit" | "center" | "tile"
    bool snapToGrid = true;
    bool confirmEmptyTrash = true;

    // [speech] (Mac OS 7.5.5 Speech control panel / PlainTalk)
    std::string defaultVoice = "Fred"; // "Fred" | "Victoria" | "Zarvox" | "Trinoids"
    int speechRate = 180;              // 100..260 wpm
    bool speakAlerts = false;

    // [accessibility] (Mac OS 7.5.5 Easy Access & CloseView)
    bool stickyKeys = false;
    bool slowKeys = false;
    bool mouseKeys = false;
    bool closeView2x = false;

    // [applemenu] (Mac OS 7.5.5 Apple Menu Options control panel)
    bool appleSubmenus = true;
    int recentAppsMax = 10;            // 5 | 10 | 15 | 20
    int recentDocsMax = 10;            // 5 | 10 | 15 | 20

    // [quicktime] (Mac OS 7.5.5 QuickTime 2.5 MoviePlayer & QuickTime Settings)
    bool qtAutoPlay = true;
    bool qtLoopMovies = false;
    int qtPlaybackQuality = 2;         // 0 = Normal, 1 = High, 2 = Best
    bool qtAudioCDAutoPlay = true;
    bool qtCdRomAutoPlay = true;
    std::string qtMusicSynth = "QuickTime Musical Instruments"; // or "General MIDI"

    // [windowshade] (Mac OS 7.5.5 WindowShade control panel)
    bool wsEnabled = true;
    int wsClickCount = 2;              // 2 or 3 clicks on title bar
    bool wsPlaySound = true;

    // [text] (Mac OS 7.5.5 Text control panel)
    std::string textBehavior = "U.S."; // "U.S." | "British" | "French" | "German" | "International"
    bool smartQuotes = false;
    int tabWidthSpaces = 4;            // 2 | 4 | 8

    // [modem] (Mac OS 7.5.5 Modem control panel)
    std::string modemPort = "Modem Port"; // "Modem Port" | "Printer Port"
    int modemBaud = 28800;                // 14400 | 28800 | 33600 | 56000
    bool modemSpeaker = true;
    bool modemToneDial = true;

    // [fileexchange] (Mac OS 7.5.5 PC Exchange control panel)
    bool pcExchangeEnabled = true;
    bool autoMapTxt = true;
    bool autoMapHtml = true;

    // [appletalk] (Mac OS 7.5.5 AppleTalk control panel; shares appleTalkActive)
    std::string appleTalkZone = "ClassicNet"; // "ClassicNet" | "Engineering" | "LocalTalk"
    std::string appleTalkPort = "Ethernet";   // "Ethernet" | "Printer Port" | "Modem Port"

    // [startupdisk] (Mac OS 7.5.5 Startup Disk control panel)
    std::string startupVolume = "Macintosh HD";
    bool playBootChime = true;

    // [users] (Mac OS 7.5.5 Users & Groups control panel)
    bool guestAccessEnabled = true;
    std::vector<std::string> extraUsers;

    // [keyboard] (Mac OS 7.5.5 Keyboard control panel)
    std::string keyboardLayout = "U.S."; // "U.S." | "British" | "French" | "German" | "Canadian - CSA" | "Dvorak"
    int keyRepeatRate = 3;               // 0 = Off .. 5 = Fast
    int keyRepeatDelay = 2;              // 0 = Long .. 3 = Short

    // [sharing] (Mac OS 7.5.5 Sharing Setup control panel)
    std::string owner_name = "Macintosh User";
    std::string macintosh_name = "Macintosh";
    bool file_sharing = false;
    bool program_linking = false;

    // [energy] (Mac OS 7.5.5 Energy Saver control panel)
    int system_sleep_min = 0;            // 0 = Never, 5, 15, 30, 60
    int display_sleep_min = 0;           // 0 = Never, 5, 15, 30, 60
    bool separate_display_sleep = false;

    // Load settings from an INI file. Returns true if the file existed and was parsed.
    bool loadFromFile(const std::string& path);

    // Save settings to an INI file with human-readable section headers and comments.
    bool saveToFile(const std::string& path) const;

    // Parse / serialize helpers (directly testable without filesystem I/O)
    bool parseString(const std::string& content);
    std::string serialize() const;
};

} // namespace mac
