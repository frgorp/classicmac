#include "emulator_config.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace mac {
namespace {

static std::string trimWS(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

static std::string toLowerStr(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static bool parseBool(const std::string& val, bool fallback) {
    std::string v = toLowerStr(trimWS(val));
    if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
    if (v == "0" || v == "false" || v == "no" || v == "off") return false;
    return fallback;
}

} // namespace

bool EmulatorConfig::parseString(const std::string& content) {
    std::istringstream iss(content);
    std::string line;
    std::string section;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string t = trimWS(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;

        if (t.front() == '[' && t.back() == ']') {
            section = toLowerStr(trimWS(t.substr(1, t.size() - 2)));
            continue;
        }

        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = toLowerStr(trimWS(t.substr(0, eq)));
        std::string val = trimWS(t.substr(eq + 1));
        if (val.size() >= 2 && ((val.front() == '"' && val.back() == '"') ||
                                (val.front() == '\'' && val.back() == '\''))) {
            val = val.substr(1, val.size() - 2);
        }

        if (section == "display" || section.empty()) {
            if (key == "color_mode") colorMode = parseBool(val, colorMode);
            else if (key == "hires_mode") hiResMode = parseBool(val, hiResMode);
            else if (key == "force_640x480") force640x480 = parseBool(val, force640x480);
            else if (key == "display_width") display_width = std::clamp(std::atoi(val.c_str()), 512, 3840);
            else if (key == "display_height") display_height = std::clamp(std::atoi(val.c_str()), 342, 2160);
            else if (key == "auto_fit_resolution") auto_fit_resolution = parseBool(val, auto_fit_resolution);
            else if (key == "immersive_mode") immersive_mode = parseBool(val, immersive_mode);
            else if (key == "scale") scale = std::clamp(std::atoi(val.c_str()), 1, 3);
            else if (key == "dynamic_scale") dynamicScale = parseBool(val, dynamicScale);
            else if (key == "sharp_scale") sharpScale = parseBool(val, sharpScale);
            else if (key == "smooth_filter") smoothFilter = parseBool(val, smoothFilter);
            else if (key == "bezel") bezel = parseBool(val, bezel);
            else if (key == "phosphor") {
                std::string p = toLowerStr(val);
                if (p == "classic_crt" || p == "pure_bw" || p == "warm_paper") phosphor = p;
            } else if (key == "desktop_pattern") {
                desktopPattern = std::clamp(std::atoi(val.c_str()), 0, 15);
            } else if (key == "custom_pattern_hex") {
                std::string hex;
                for (char c : val) {
                    if (std::isxdigit(static_cast<unsigned char>(c))) {
                        hex.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
                    }
                }
                customPatternHex = (hex.size() == 16) ? hex : "";
            } else if (key == "custom_pattern_fg") {
                customPatternFg = std::clamp(std::atoi(val.c_str()), 0, 7);
            } else if (key == "custom_pattern_bg") {
                customPatternBg = std::clamp(std::atoi(val.c_str()), 0, 7);
            } else if (key == "crt_preset") crtPreset = parseBool(val, crtPreset);
            else if (key == "scanlines") scanlines = parseBool(val, scanlines);
            else if (key == "custom_shader") customShaderFile = val;
        }
        if (section == "cpu" || section == "emulator" || section == "display" || section == "boot" || section.empty()) {
            if (key == "turbo_speed") turboSpeed = parseBool(val, turboSpeed);
            else if (key == "force_640x480") force640x480 = parseBool(val, force640x480);
            else if (key == "cpu_arch") {
                std::string a = toLowerStr(val);
                if (a == "ppc" || a == "powerpc") cpuArch = "ppc";
                else if (a == "68k" || a == "m68k") cpuArch = "68k";
                else if (a == "auto") cpuArch = "auto";
            }
        }
        if (section == "audio" || section.empty()) {
            if (key == "muted") muteAudio = parseBool(val, muteAudio);
            else if (key == "volume") volume = std::clamp(std::strtof(val.c_str(), nullptr), 0.0f, 1.0f);
            else if (key == "alert_volume") alertVolume = std::clamp(std::atoi(val.c_str()), 0, 7);
            else if (key == "alert_sound") {
                std::string s = toLowerStr(val);
                if (s == "simple beep" || s == "simple_beep" || s == "beep") alertSound = "simple_beep";
                else if (s == "sosumi") alertSound = "sosumi";
                else if (s == "quack") alertSound = "quack";
                else if (s == "wild eep" || s == "wild_eep") alertSound = "wild_eep";
                else if (s == "droplet") alertSound = "droplet";
            }
        }
        if (section == "boot" || section.empty()) {
            if (key == "fast_boot") fastBoot = parseBool(val, fastBoot);
        }
        if (section == "storage" || section.empty()) {
            if (key == "host_volume_dir" || key == "shared_dir") hostVolumeDir = val;
            else if (key == "host_volume_name" || key == "shared_volume_name") {
                if (!val.empty()) hostVolumeName = val;
            }
        }
        if (section == "network" || section == "system" || section == "chooser" || section.empty()) {
            if (key == "user_name" || key == "owner_name") userName = val;
            else if (key == "appletalk_active" || key == "appletalk") appleTalkActive = parseBool(val, appleTalkActive);
            else if (key == "chooser_driver") { if (!val.empty()) chooserDriver = val; }
            else if (key == "chooser_device") { if (!val.empty()) chooserDevice = val; }
            else if (key == "tcp_connect_via" || key == "tcpConnectVia") { if (!val.empty()) tcpConnectVia = val; }
            else if (key == "tcp_configure" || key == "tcpConfigure") { if (!val.empty()) tcpConfigure = val; }
            else if (key == "tcp_ip_address" || key == "tcpIpAddress") tcpIpAddress = val;
            else if (key == "tcp_subnet_mask" || key == "tcpSubnetMask") tcpSubnetMask = val;
            else if (key == "tcp_router" || key == "tcpRouter") tcpRouter = val;
            else if (key == "tcp_name_servers" || key == "tcpNameServers") tcpNameServers = val;
        }
        if (section == "extensions" || section == "system" || section == "display" || section.empty()) {
            if (key == "disabled_extensions") disabled_extensions = val;
        }
        if (section == "views" || section == "finder" || section == "system" || section.empty()) {
            if (key == "show_size" || key == "view_show_size") view_show_size = parseBool(val, view_show_size);
            else if (key == "show_kind" || key == "view_show_kind") view_show_kind = parseBool(val, view_show_kind);
            else if (key == "show_label" || key == "view_show_label") view_show_label = parseBool(val, view_show_label);
            else if (key == "show_date" || key == "view_show_date") view_show_date = parseBool(val, view_show_date);
            else if (key == "snap_to_grid" || key == "view_snap_to_grid") view_snap_to_grid = parseBool(val, view_snap_to_grid);
            else if (key == "small_icons" || key == "view_small_icons") view_small_icons = parseBool(val, view_small_icons);
            else if (key == "calc_folder_sizes" || key == "view_calc_folder_sizes") view_calc_folder_sizes = parseBool(val, view_calc_folder_sizes);
        }
        if (section == "datetime" || section == "clock" || section == "system" || section.empty()) {
            if (key == "clock_24h" || key == "24h" || key == "use_24h") clock_24h = parseBool(val, clock_24h);
            else if (key == "show_seconds") show_seconds = parseBool(val, show_seconds);
            else if (key == "show_day_of_week") show_day_of_week = parseBool(val, show_day_of_week);
            else if (key == "flash_separators") flash_separators = parseBool(val, flash_separators);
        }
        if (section == "input") {
            auto speed3 = [&](const std::string& v, int cur, const char* a, const char* b, const char* c) {
                if (v == a) return 0;
                if (v == b) return 1;
                if (v == c) return 2;
                return (v.empty() || !std::isdigit(static_cast<unsigned char>(v[0]))) ? cur : std::clamp(std::atoi(v.c_str()), 0, 2);
            };
            if (key == "double_click_speed") double_click_speed = speed3(val, double_click_speed, "slow", "medium", "fast");
            else if (key == "key_repeat_rate") key_repeat_rate = speed3(val, key_repeat_rate, "slow", "medium", "fast");
            else if (key == "key_repeat_delay") key_repeat_delay = speed3(val, key_repeat_delay, "long", "medium", "short");
        }
        if (section == "general") {
            if (key == "menu_blink") menu_blink = std::clamp(std::atoi(val.c_str()), 0, 3);
            else if (key == "caret_blink") {
                if (val == "slow") caret_blink = 0;
                else if (val == "medium") caret_blink = 1;
                else if (val == "fast") caret_blink = 2;
                else caret_blink = std::clamp(std::atoi(val.c_str()), 0, 2);
            } else if (key == "show_launcher_at_startup") show_launcher_at_startup = parseBool(val, show_launcher_at_startup);
            else if (key == "protect_system_folder") protectSystemFolder = parseBool(val, protectSystemFolder);
            else if (key == "protect_apps_folder") protectAppsFolder = parseBool(val, protectAppsFolder);
            else if (key == "warn_improper_shutdown") warnImproperShutdown = parseBool(val, warnImproperShutdown);
            else if (key == "show_desktop_in_background") showDesktopInBackground = parseBool(val, showDesktopInBackground);
        }
        if (section == "macweb" || section == "browser") {
            if (key == "prefer_dark_mode" || key == "dark_mode") prefer_dark_mode = parseBool(val, prefer_dark_mode);
        }
        if (section == "sharing") {
            if (key == "owner_name" && !val.empty()) {
                owner_name = val;
                if (val != "Macintosh User" || userName == "Macintosh User") userName = val;
            }
            else if (key == "macintosh_name" && !val.empty()) macintosh_name = val;
            else if (key == "file_sharing") file_sharing = parseBool(val, file_sharing);
            else if (key == "program_linking") program_linking = parseBool(val, program_linking);
        }
        if (section == "energy") {
            if (key == "system_sleep_min") system_sleep_min = std::clamp(std::atoi(val.c_str()), 0, 60);
            else if (key == "display_sleep_min") display_sleep_min = std::clamp(std::atoi(val.c_str()), 0, 60);
            else if (key == "separate_display_sleep") separate_display_sleep = parseBool(val, separate_display_sleep);
        }
        if (section == "labels") {
            for (int i = 0; i < 7; ++i) {
                if (key == "label_" + std::to_string(i) && !val.empty()) labelNames[static_cast<size_t>(i)] = val;
                else if (key == "color_" + std::to_string(i)) labelColorIdx[static_cast<size_t>(i)] = static_cast<uint8_t>(std::clamp(std::atoi(val.c_str()), 0, 7));
            }
        }
        if (section == "recent") {
            if (key.rfind("recent_", 0) == 0 && !val.empty() && recentFiles.size() < 8) {
                recentFiles.push_back(val);
            }
        }
        if (section == "numbers") {
            if (key == "region" && !val.empty()) numFormatRegion = val;
            else if (key == "decimal_sep" && !val.empty()) numDecimalSep = (val == "space") ? ' ' : val[0];
            else if (key == "thousands_sep" && !val.empty()) numThousandsSep = (val == "space") ? ' ' : (val == "none" ? '\0' : val[0]);
            else if (key == "currency_sym" && !val.empty()) numCurrencySym = val;
            else if (key == "currency_prefix") numCurrencyPrefix = parseBool(val, numCurrencyPrefix);
            else if (key == "metric_units") numMetricUnits = parseBool(val, numMetricUnits);
        }
        if (section == "startup") {
            if (key.rfind("item_", 0) == 0 && !val.empty()) startupItems.push_back(val);
        }
        if (section == "sound") {
            if (key == "alert_sound_name" && !val.empty()) alertSoundName = val;
        }
        if (section == "appearance") {
            if (key == "highlight_color" && !val.empty()) highlightColorName = val;
            else if (key == "window_color" && !val.empty()) windowColorName = val;
            else if (key == "windowshade_sound") windowShadeSound = parseBool(val, windowShadeSound);
        }
        if (section == "desktop") {
            if (key == "pattern_preset" && !val.empty()) patternPreset = val;
            else if (key == "wallpaper") wallpaper = val;
            else if (key == "wallpaper_mode" && !val.empty()) {
                std::string m = toLowerStr(val);
                if (m == "fill" || m == "fit" || m == "center" || m == "tile") wallpaperMode = m;
            }
            else if (key == "snap_to_grid") snapToGrid = parseBool(val, snapToGrid);
            else if (key == "confirm_empty_trash") confirmEmptyTrash = parseBool(val, confirmEmptyTrash);
        }
        if (section == "speech") {
            if (key == "default_voice" && !val.empty()) defaultVoice = val;
            else if (key == "speech_rate") speechRate = std::clamp(std::atoi(val.c_str()), 100, 260);
            else if (key == "speak_alerts") speakAlerts = parseBool(val, speakAlerts);
        }
        if (section == "accessibility") {
            if (key == "sticky_keys") stickyKeys = parseBool(val, stickyKeys);
            else if (key == "slow_keys") slowKeys = parseBool(val, slowKeys);
            else if (key == "mouse_keys") mouseKeys = parseBool(val, mouseKeys);
            else if (key == "close_view_2x" || key == "closeview_2x") closeView2x = parseBool(val, closeView2x);
        }
        if (section == "applemenu") {
            if (key == "apple_submenus" || key == "submenus") appleSubmenus = parseBool(val, appleSubmenus);
            else if (key == "recent_apps_max") recentAppsMax = std::clamp(std::atoi(val.c_str()), 5, 20);
            else if (key == "recent_docs_max") recentDocsMax = std::clamp(std::atoi(val.c_str()), 5, 20);
        }
        if (section == "quicktime") {
            if (key == "auto_play") qtAutoPlay = parseBool(val, qtAutoPlay);
            else if (key == "loop_movies") qtLoopMovies = parseBool(val, qtLoopMovies);
            else if (key == "playback_quality") qtPlaybackQuality = std::clamp(std::atoi(val.c_str()), 0, 2);
            else if (key == "audio_cd_autoplay") qtAudioCDAutoPlay = parseBool(val, qtAudioCDAutoPlay);
            else if (key == "cdrom_autoplay") qtCdRomAutoPlay = parseBool(val, qtCdRomAutoPlay);
            else if (key == "music_synth" && !val.empty()) qtMusicSynth = val;
        }
        if (section == "windowshade") {
            if (key == "enabled") wsEnabled = parseBool(val, wsEnabled);
            else if (key == "click_count") wsClickCount = (std::atoi(val.c_str()) >= 3) ? 3 : 2;
            else if (key == "play_sound") wsPlaySound = parseBool(val, wsPlaySound);
        }
        if (section == "text") {
            if (key == "behavior" && !val.empty()) textBehavior = val;
            else if (key == "smart_quotes") smartQuotes = parseBool(val, smartQuotes);
            else if (key == "tab_width_spaces") {
                int tw = std::atoi(val.c_str());
                tabWidthSpaces = (tw <= 2) ? 2 : (tw >= 8 ? 8 : 4);
            }
        }
        if (section == "modem") {
            if (key == "port" && !val.empty()) modemPort = val;
            else if (key == "baud") {
                int b = std::atoi(val.c_str());
                if (b == 14400 || b == 28800 || b == 33600 || b == 56000) modemBaud = b;
            } else if (key == "speaker") modemSpeaker = parseBool(val, modemSpeaker);
            else if (key == "tone_dial") modemToneDial = parseBool(val, modemToneDial);
        }
        if (section == "fileexchange") {
            if (key == "enabled") pcExchangeEnabled = parseBool(val, pcExchangeEnabled);
            else if (key == "auto_map_txt") autoMapTxt = parseBool(val, autoMapTxt);
            else if (key == "auto_map_html") autoMapHtml = parseBool(val, autoMapHtml);
        }
        if (section == "appletalk") {
            if (key == "active" || key == "appletalk_active") appleTalkActive = parseBool(val, appleTalkActive);
            else if (key == "zone" && !val.empty()) appleTalkZone = val;
            else if (key == "port" && !val.empty()) appleTalkPort = val;
        }
        if (section == "startupdisk") {
            if (key == "startup_volume" && !val.empty()) startupVolume = val;
            else if (key == "play_boot_chime") playBootChime = parseBool(val, playBootChime);
        }
        if (section == "users") {
            if (key == "guest_access_enabled" || key == "guest_enabled") guestAccessEnabled = parseBool(val, guestAccessEnabled);
            else if (key.rfind("user_", 0) == 0 && !val.empty()) extraUsers.push_back(val);
        }
        if (section == "keyboard") {
            if (key == "layout" && !val.empty()) keyboardLayout = val;
            else if (key == "repeat_rate") keyRepeatRate = std::clamp(std::atoi(val.c_str()), 0, 5);
            else if (key == "delay_until_repeat") keyRepeatDelay = std::clamp(std::atoi(val.c_str()), 0, 3);
        }
        if (section == "screensaver") {
            if (key == "screensaver_mode" || key == "mode") {
                if (val == "paper_planes" || val == "starfield" || val == "bouncing_macs") screensaver_mode = val;
            } else if (key == "screensaver_timeout_min" || key == "timeout_min") {
                screensaver_timeout_min = std::clamp(std::atoi(val.c_str()), 0, 120);
            }
        }
        if (section == "bookmarks") {
            size_t pipe = val.find('|');
            if (pipe != std::string::npos) {
                std::string bTitle = trimWS(val.substr(0, pipe));
                std::string bUrl = trimWS(val.substr(pipe + 1));
                if (!bUrl.empty()) {
                    if (bTitle.empty()) bTitle = bUrl;
                    bookmarks.emplace_back(bTitle, bUrl);
                }
            } else if (!val.empty()) {
                bookmarks.emplace_back(key, val);
            }
        }
    }
    return true;
}

std::string EmulatorConfig::serialize() const {
    char volBuf[32];
    std::snprintf(volBuf, sizeof(volBuf), "%.2f", std::clamp(volume, 0.0f, 1.0f));

    std::string normArch = (cpuArch == "ppc" || cpuArch == "68k") ? cpuArch : "auto";

    std::string normSound = (alertSound == "simple_beep" || alertSound == "sosumi" ||
                             alertSound == "quack" || alertSound == "wild_eep" ||
                             alertSound == "droplet") ? alertSound : "sosumi";

    std::ostringstream oss;
    oss << "# ClassicMac Configuration (classicmac.ini)\n"
        << "# Saved automatically on exit or via Emulator -> Save Settings\n\n"
        << "[display]\n"
        << "color_mode = " << (colorMode ? "true" : "false") << "\n"
        << "hires_mode = " << (hiResMode ? "true" : "false") << "\n"
        << "force_640x480 = " << (force640x480 ? "true" : "false") << "\n"
        << "display_width = " << std::clamp(display_width, 512, 3840) << "\n"
        << "display_height = " << std::clamp(display_height, 342, 2160) << "\n"
        << "auto_fit_resolution = " << (auto_fit_resolution ? "true" : "false") << "\n"
        << "immersive_mode = " << (immersive_mode ? "true" : "false") << "\n"
        << "scale = " << std::clamp(scale, 1, 3) << "\n"
        << "dynamic_scale = " << (dynamicScale ? "true" : "false") << "\n"
        << "sharp_scale = " << (sharpScale ? "true" : "false") << "\n"
        << "smooth_filter = " << (smoothFilter ? "true" : "false") << "\n"
        << "bezel = " << (bezel ? "true" : "false") << "\n"
        << "phosphor = " << phosphor << "\n"
        << "desktop_pattern = " << std::clamp(desktopPattern, 0, 15) << "\n"
        << "custom_pattern_hex = " << customPatternHex << "\n"
        << "custom_pattern_fg = " << std::clamp(customPatternFg, 0, 7) << "\n"
        << "custom_pattern_bg = " << std::clamp(customPatternBg, 0, 7) << "\n"
        << "crt_preset = " << (crtPreset ? "true" : "false") << "\n"
        << "scanlines = " << (scanlines ? "true" : "false") << "\n"
        << "custom_shader = " << customShaderFile << "\n\n"
        << "[cpu]\n"
        << "turbo_speed = " << (turboSpeed ? "true" : "false") << "\n"
        << "cpu_arch = " << normArch << "\n\n"
        << "[audio]\n"
        << "muted = " << (muteAudio ? "true" : "false") << "\n"
        << "volume = " << volBuf << "\n"
        << "alert_volume = " << std::clamp(alertVolume, 0, 7) << "\n"
        << "alert_sound = " << normSound << "\n\n"
        << "[boot]\n"
        << "fast_boot = " << (fastBoot ? "true" : "false") << "\n\n"
        << "[storage]\n"
        << "# Host directory bound as a persistent Classic Mac volume (leave empty to disable)\n"
        << "host_volume_dir = " << hostVolumeDir << "\n"
        << "host_volume_name = " << (hostVolumeName.empty() ? "Shared HD" : hostVolumeName) << "\n\n"
        << "[network]\n"
        << "user_name = " << userName << "\n"
        << "appletalk_active = " << (appleTalkActive ? "true" : "false") << "\n"
        << "chooser_driver = " << (chooserDriver.empty() ? "LaserWriter 8" : chooserDriver) << "\n"
        << "chooser_device = " << (chooserDevice.empty() ? "LaserWriter Pro 630" : chooserDevice) << "\n"
        << "tcp_connect_via = " << tcpConnectVia << "\n"
        << "tcp_configure = " << tcpConfigure << "\n"
        << "tcp_ip_address = " << tcpIpAddress << "\n"
        << "tcp_subnet_mask = " << tcpSubnetMask << "\n"
        << "tcp_router = " << tcpRouter << "\n"
        << "tcp_name_servers = " << tcpNameServers << "\n\n"
        << "[extensions]\n"
        << "disabled_extensions = " << disabled_extensions << "\n\n"
        << "[views]\n"
        << "show_size = " << (view_show_size ? "true" : "false") << "\n"
        << "show_kind = " << (view_show_kind ? "true" : "false") << "\n"
        << "show_label = " << (view_show_label ? "true" : "false") << "\n"
        << "show_date = " << (view_show_date ? "true" : "false") << "\n"
        << "snap_to_grid = " << (view_snap_to_grid ? "true" : "false") << "\n"
        << "small_icons = " << (view_small_icons ? "true" : "false") << "\n"
        << "calc_folder_sizes = " << (view_calc_folder_sizes ? "true" : "false") << "\n\n"
        << "[datetime]\n"
        << "clock_24h = " << (clock_24h ? "true" : "false") << "\n"
        << "show_seconds = " << (show_seconds ? "true" : "false") << "\n"
        << "show_day_of_week = " << (show_day_of_week ? "true" : "false") << "\n"
        << "flash_separators = " << (flash_separators ? "true" : "false") << "\n\n"
        << "[screensaver]\n"
        << "screensaver_mode = " << screensaver_mode << "\n"
        << "screensaver_timeout_min = " << screensaver_timeout_min << "\n\n"
        << "[macweb]\n"
        << "prefer_dark_mode = " << (prefer_dark_mode ? "true" : "false") << "\n\n"
        << "[general]\n"
        << "menu_blink = " << std::clamp(menu_blink, 0, 3) << "\n"
        << "caret_blink = " << (caret_blink <= 0 ? "slow" : (caret_blink == 1 ? "medium" : "fast")) << "\n"
        << "show_launcher_at_startup = " << (show_launcher_at_startup ? "true" : "false") << "\n"
        << "protect_system_folder = " << (protectSystemFolder ? "true" : "false") << "\n"
        << "protect_apps_folder = " << (protectAppsFolder ? "true" : "false") << "\n"
        << "warn_improper_shutdown = " << (warnImproperShutdown ? "true" : "false") << "\n"
        << "show_desktop_in_background = " << (showDesktopInBackground ? "true" : "false") << "\n\n"
        << "[input]\n"
        << "double_click_speed = " << (double_click_speed <= 0 ? "slow" : (double_click_speed == 1 ? "medium" : "fast")) << "\n"
        << "key_repeat_rate = " << (key_repeat_rate <= 0 ? "slow" : (key_repeat_rate == 1 ? "medium" : "fast")) << "\n"
        << "key_repeat_delay = " << (key_repeat_delay <= 0 ? "long" : (key_repeat_delay == 1 ? "medium" : "short")) << "\n\n"
        << "[sharing]\n"
        << "owner_name = " << ((owner_name == "Macintosh User" && userName != "Macintosh User") ? userName : owner_name) << "\n"
        << "macintosh_name = " << macintosh_name << "\n"
        << "file_sharing = " << (file_sharing ? "true" : "false") << "\n"
        << "program_linking = " << (program_linking ? "true" : "false") << "\n\n"
        << "[energy]\n"
        << "system_sleep_min = " << std::clamp(system_sleep_min, 0, 60) << "\n"
        << "display_sleep_min = " << std::clamp(display_sleep_min, 0, 60) << "\n"
        << "separate_display_sleep = " << (separate_display_sleep ? "true" : "false") << "\n\n"
        << "[labels]\n";
    for (int i = 0; i < 7; ++i) {
        oss << "label_" << i << " = " << labelNames[static_cast<size_t>(i)] << "\n";
        oss << "color_" << i << " = " << static_cast<int>(labelColorIdx[static_cast<size_t>(i)]) << "\n";
    }
    oss << "\n[recent]\n";
    for (size_t i = 0; i < recentFiles.size() && i < 8; ++i) {
        oss << "recent_" << i << " = " << recentFiles[i] << "\n";
    }
    oss << "\n[numbers]\n"
        << "region = " << numFormatRegion << "\n"
        << "decimal_sep = " << (numDecimalSep == ' ' ? std::string("space") : std::string(1, numDecimalSep)) << "\n"
        << "thousands_sep = " << (numThousandsSep == ' ' ? std::string("space") : (numThousandsSep == '\0' ? std::string("none") : std::string(1, numThousandsSep))) << "\n"
        << "currency_sym = " << numCurrencySym << "\n"
        << "currency_prefix = " << (numCurrencyPrefix ? "true" : "false") << "\n"
        << "metric_units = " << (numMetricUnits ? "true" : "false") << "\n"
        << "\n[startup]\n";
    for (size_t i = 0; i < startupItems.size(); ++i) {
        oss << "item_" << i << " = " << startupItems[i] << "\n";
    }
    oss << "\n[sound]\n"
        << "alert_sound_name = " << alertSoundName << "\n"
        << "\n[appearance]\n"
        << "highlight_color = " << highlightColorName << "\n"
        << "window_color = " << windowColorName << "\n"
        << "windowshade_sound = " << (windowShadeSound ? "true" : "false") << "\n"
        << "\n[desktop]\n"
        << "pattern_preset = " << patternPreset << "\n"
        << "wallpaper = " << wallpaper << "\n"
        << "wallpaper_mode = " << ((wallpaperMode == "fit" || wallpaperMode == "center" || wallpaperMode == "tile") ? wallpaperMode : "fill") << "\n"
        << "snap_to_grid = " << (snapToGrid ? "true" : "false") << "\n"
        << "confirm_empty_trash = " << (confirmEmptyTrash ? "true" : "false") << "\n"
        << "\n[speech]\n"
        << "default_voice = " << defaultVoice << "\n"
        << "speech_rate = " << std::clamp(speechRate, 100, 260) << "\n"
        << "speak_alerts = " << (speakAlerts ? "true" : "false") << "\n"
        << "\n[accessibility]\n"
        << "sticky_keys = " << (stickyKeys ? "true" : "false") << "\n"
        << "slow_keys = " << (slowKeys ? "true" : "false") << "\n"
        << "mouse_keys = " << (mouseKeys ? "true" : "false") << "\n"
        << "close_view_2x = " << (closeView2x ? "true" : "false") << "\n"
        << "\n[applemenu]\n"
        << "apple_submenus = " << (appleSubmenus ? "true" : "false") << "\n"
        << "recent_apps_max = " << std::clamp(recentAppsMax, 5, 20) << "\n"
        << "recent_docs_max = " << std::clamp(recentDocsMax, 5, 20) << "\n"
        << "\n[quicktime]\n"
        << "auto_play = " << (qtAutoPlay ? "true" : "false") << "\n"
        << "loop_movies = " << (qtLoopMovies ? "true" : "false") << "\n"
        << "playback_quality = " << std::clamp(qtPlaybackQuality, 0, 2) << "\n"
        << "audio_cd_autoplay = " << (qtAudioCDAutoPlay ? "true" : "false") << "\n"
        << "cdrom_autoplay = " << (qtCdRomAutoPlay ? "true" : "false") << "\n"
        << "music_synth = " << (qtMusicSynth.empty() ? "QuickTime Musical Instruments" : qtMusicSynth) << "\n"
        << "\n[windowshade]\n"
        << "enabled = " << (wsEnabled ? "true" : "false") << "\n"
        << "click_count = " << ((wsClickCount >= 3) ? 3 : 2) << "\n"
        << "play_sound = " << (wsPlaySound ? "true" : "false") << "\n"
        << "\n[text]\n"
        << "behavior = " << textBehavior << "\n"
        << "smart_quotes = " << (smartQuotes ? "true" : "false") << "\n"
        << "tab_width_spaces = " << tabWidthSpaces << "\n"
        << "\n[modem]\n"
        << "port = " << modemPort << "\n"
        << "baud = " << modemBaud << "\n"
        << "speaker = " << (modemSpeaker ? "true" : "false") << "\n"
        << "tone_dial = " << (modemToneDial ? "true" : "false") << "\n"
        << "\n[fileexchange]\n"
        << "enabled = " << (pcExchangeEnabled ? "true" : "false") << "\n"
        << "auto_map_txt = " << (autoMapTxt ? "true" : "false") << "\n"
        << "auto_map_html = " << (autoMapHtml ? "true" : "false") << "\n"
        << "\n[appletalk]\n"
        << "active = " << (appleTalkActive ? "true" : "false") << "\n"
        << "zone = " << appleTalkZone << "\n"
        << "port = " << appleTalkPort << "\n"
        << "\n[startupdisk]\n"
        << "startup_volume = " << (startupVolume.empty() ? "Macintosh HD" : startupVolume) << "\n"
        << "play_boot_chime = " << (playBootChime ? "true" : "false") << "\n"
        << "\n[users]\n"
        << "guest_access_enabled = " << (guestAccessEnabled ? "true" : "false") << "\n";
    for (size_t i = 0; i < extraUsers.size(); ++i) {
        oss << "user_" << i << " = " << extraUsers[i] << "\n";
    }
    oss << "\n[keyboard]\n"
        << "layout = " << (keyboardLayout.empty() ? "U.S." : keyboardLayout) << "\n"
        << "repeat_rate = " << std::clamp(keyRepeatRate, 0, 5) << "\n"
        << "delay_until_repeat = " << std::clamp(keyRepeatDelay, 0, 3) << "\n";
    oss
        << "\n[bookmarks]\n";
    for (size_t i = 0; i < bookmarks.size(); ++i) {
        oss << "bookmark_" << i << " = " << bookmarks[i].first << "|" << bookmarks[i].second << "\n";
    }
    return oss.str();
}

bool EmulatorConfig::loadFromFile(const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    return parseString(ss.str());
}

bool EmulatorConfig::saveToFile(const std::string& path) const {
    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;
    out << serialize();
    return out.good();
}

} // namespace mac
