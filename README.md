# ClassicMac — ROM-Free Mac OS 7.5.5 Emulator (Motorola 68020 & PowerPC)

An immediately launchable **Classic Macintosh (Mac OS 7.5.5 / Motorola 68000–68020 & PowerPC G3)** emulator written in **C++17** with a self-contained **SDL2 + OpenGL + Dear ImGui** frontend — **no proprietary Apple ROM dump or System boot disk required**.

Just build and run `./classicmac` (Linux) or `classicmac.exe` (Windows x64) to boot straight into a working Color or Monochrome Mac OS 7.5.5 desktop — run it directly in any browser via **WebAssembly** ([`web/`](web/README.md), auto-deployed to GitHub Pages via [`.github/workflows/pages.yml`](.github/workflows/pages.yml)) — or pass `--open <app.sit/.dsk/.bin>` to directly unpack and launch vintage 68k, PowerPC, and Fat-binary Macintosh software with real Color QuickDraw, live streaming sound/music, and persistent saves.

---

## Screenshots

| ClassicMac WebAssembly — Crisp 1:1 Mac OS 7.5.5 Desktop (WebGL Sharp-Bilinear + IDBFS) | ClassicMac WebAssembly — Zero-VM Direct Standalone App (`?app=iron-crusade`) |
| :---: | :---: |
| ![ClassicMac WebAssembly Desktop](docs/screenshots/wasm_browser_desktop.png) | ![ClassicMac WebAssembly Standalone App](docs/screenshots/wasm_browser_iron_crusade.png) |

| ClassicMac WebAssembly — Direct Standalone App Launcher (`?mode=app`, No VM Boot) | `Iron Crusade: Sector 40K` — Solar Guard Regiment (Tanks, Artillery, Officer Aura & SFX) |
| :---: | :---: |
| ![ClassicMac Direct App Launcher](docs/screenshots/wasm_browser_standalone_launcher.png) | ![Iron Crusade 40K Solar Guard](docs/screenshots/iron_crusade_40k_guard.png) |

| Intel Mac UEFI Bare-Metal OS (`BOOTX64.EFI` on OVMF GOP) | Raspberry Pi 3B AArch64 Bare-Metal OS (`kernel8.img` VideoCore FB) |
| :---: | :---: |
| ![Intel Mac UEFI Bare-Metal OS](docs/screenshots/baremetal_uefi_mac.png) | ![Raspberry Pi AArch64 Bare-Metal OS](docs/screenshots/baremetal_rpi_aarch64.png) |

| MacWeb Navigator 3.0 — Live Wikipedia (`Macintosh`, Vector 2022) | MacWeb Navigator 3.0 — Live YouTube `/watch` (Poster, Surrogates & Related) |
| :---: | :---: |
| ![MacWeb Live Wikipedia Macintosh](docs/screenshots/macweb_wikipedia_macintosh.png) | ![MacWeb Live YouTube Watch](docs/screenshots/macweb_youtube_watch.png) |

| MacWeb Navigator 3.0 — Live MDN HTML Docs (3-Column + Fixed `<summary>`) | Packaged HFS `.dsk` Mounted on ClassicMac (`tools/macpkg` + `HelloPPC`) |
| :---: | :---: |
| ![MacWeb Live MDN HTML Docs](docs/screenshots/macweb_mdn_html.png) | ![Packaged HFS Disk Mounted](docs/screenshots/hfs_packaged_disk.png) |

| Native PowerPC G4 Bare-Metal OS (`ofw_ppc` — Zero PPC Emulation!) | MacWeb Navigator 3.0 Chrome + Live DuckDuckGo HTML |
| :---: | :---: |
| ![Native PowerPC G4 Bare-Metal OS](docs/screenshots/baremetal_ofw_ppc_g4.png) | ![MacWeb Navigator 3.0 DuckDuckGo](docs/screenshots/macweb_navigator_duckduckgo.png) |

| Portable Bare-Metal ClassicMac OS (`bm::hal` + Preemptive AppSandbox) | MacWeb 1996 Netscape Navigator 3.0 Chrome + Live `youtube.ca` |
| :---: | :---: |
| ![Bare-Metal ClassicMac OS](docs/screenshots/baremetal_qemu_os755.png) | ![MacWeb Navigator 3.0 Chrome & YouTube](docs/screenshots/macweb_navigator_youtube_ca.png) |

| Embedded `MacWeb 7.5` Navigator 3.0 Pixel-Art Icon Toolbar & Key Bar | `--single-app` Mode (Bezel-Free Standalone `Neon Snake (PPC)`) |
| :---: | :---: |
| ![Embedded MacWeb 7.5 Navigator Chrome](docs/screenshots/os755_embedded_navigator_chrome.png) | ![Single-App Mode PPC](docs/screenshots/single_app_mode_ppc.png) |

| Classic Mac `wallpapers/` Pack (`Happy Mac Pattern`) & Scrollable Picker | Standalone `apps/system_profiler/` (4 Tabs, Host & Real Mac OS) |
| :---: | :---: |
| ![Happy Mac Pattern Wallpaper & Picker](docs/screenshots/os755_wallpapers_happy_mac.png) | ![Standalone Apple System Profiler](docs/screenshots/standalone_system_profiler_app.png) |

| MacWeb Live GitHub (`frgorp/classicmac`) — Chromium-Grade Rendering | MacWeb Live Hacker News (`news.ycombinator.com`) — Clean Spacer Rows |
| :---: | :---: |
| ![MacWeb Live GitHub](docs/screenshots/macweb_live_github_s32.png) | ![MacWeb Live Hacker News](docs/screenshots/macweb_live_hn_s32.png) |

| `Keyboard` CP (`Vintage Linen`), Balloon Help & Draggable Icons | MacWeb Sprint 31: `clip-path` Shapes, `::backdrop` Gradient & RFC 3394 `AES-KW` |
| :---: | :---: |
| ![Keyboard CP, Balloon Help & Draggable Icons](docs/screenshots/os755_keyboard_balloons_grid.png) | ![MacWeb Sprint 31 clip-path, AES-KW & inert](docs/screenshots/macweb_standards_sprint31.png) |

| Standalone `apps/script_editor/` (AppleScript IDE, Host & Real Mac) | Standalone `apps/disk_first_aid/` (HFS/MFS Verifier, Host & Real Mac) |
| :---: | :---: |
| ![Standalone Script Editor App](docs/screenshots/standalone_script_editor_app.png) | ![Standalone Disk First Aid App](docs/screenshots/standalone_disk_first_aid_app.png) |

| `Bondi Wave` Wallpaper, Desktop Context Menu & Folder Protection | MacWeb Sprint 30: `text-wrap: balance`, Elliptical Radius & Web Crypto JWK |
| :---: | :---: |
| ![Bondi Wave, Context Menu & Folder Protection](docs/screenshots/os755_context_protect_bondi.png) | ![MacWeb Sprint 30 Elliptical Radius & Web Crypto JWK](docs/screenshots/macweb_standards_sprint30.png) |

| Standalone `apps/calculator/` (Scientific + Paper Tape, Host & Real Mac) | Standalone `apps/movieplayer/` (QuickTime 2.5 Boing Globe, Host & Real Mac) |
| :---: | :---: |
| ![Standalone Calculator App](docs/screenshots/standalone_calculator_app.png) | ![Standalone MoviePlayer App](docs/screenshots/standalone_movieplayer_app.png) |

| `Desktop Patterns & Pictures` (`Sierra Sunset`) & Centered Windows | Six Clean-Room Built-In Classic Macintosh Wallpapers |
| :---: | :---: |
| ![Desktop Wallpapers & Centered Windows](docs/screenshots/os755_wallpapers_centered.png) | ![Six Classic Mac Wallpapers](docs/screenshots/os755_all_wallpapers.png) |

| Standalone `apps/macpaint/` (Linux, Win64 & Real Classic Mac OS) | Standalone `apps/simpletext/` (Linux, Win64 & Real Classic Mac OS) |
| :---: | :---: |
| ![Standalone MacPaint App](docs/screenshots/standalone_macpaint_app.png) | ![Standalone SimpleText App](docs/screenshots/standalone_simpletext_app.png) |

| Centered PPC App at `1024×684` + Clean Color Reset on Exit | MacWeb Sprint 29: Relative Colors, `oklch` `color-mix()`, `dvh` & `elementFromPoint` |
| :---: | :---: |
| ![Centered PPC App](docs/screenshots/ppc_centered_window.png) | ![MacWeb Sprint 29 Relative Colors & elementFromPoint](docs/screenshots/macweb_standards_sprint29.png) |

| `File Sharing Monitor`, `QuickTime Settings` CP & Finder Column Sort | MacWeb Standards: Continuous Gradient Text, `text-stroke` & Constructable CSS |
| :---: | :---: |
| ![File Sharing Monitor, QuickTime CP & Column Sort](docs/screenshots/os755_fsmon_qt_sort.png) | ![MacWeb Sprint 28 Continuous Gradient Text & Constructable CSS](docs/screenshots/macweb_standards_sprint28.png) |

| Native PowerPC `Neon Snake & Maze Nibbles (PPC)` — Cross Maze & AI | MacWeb Classic Mac Mode — Live Macintosh Repository |
| :---: | :---: |
| ![Neon Snake PPC Cross Maze](docs/screenshots/snake_ppc_cross_maze.png) | ![MacWeb Macintosh Repository Live](docs/screenshots/macweb_macrepo_s28.png) |

| `Startup Disk` CP, `Users & Groups` CP & Finder Type-Select | MacWeb Standards: `background-clip: text`, CSS Trig/Math & `setHTML()` XSS Sanitizer |
| :---: | :---: |
| ![Startup Disk, Users & Groups & Type-Select](docs/screenshots/os755_startupdisk_users_typeselect.png) | ![MacWeb Sprint 27 background-clip text, Trig/Math & setHTML](docs/screenshots/macweb_standards_sprint27.png) |

| Native PowerPC `Classic Reversi AI (PPC)` — Glossy 3D Discs & Positional AI | MacWeb Google Search — Zero-Clip Button Padding Polish |
| :---: | :---: |
| ![Classic Reversi AI PPC Midgame](docs/screenshots/reversi_ppc_midgame.png) | ![MacWeb Google Search Polished](docs/screenshots/macweb_google_search_polished.png) |

| `PC Exchange` CP, `AppleTalk` CP & Live Mounted `RAM Disk` Volume | MacWeb Standards: CSS `@scope`, HTML5 MathML (`<math>`), `DurationFormat` & Web Locks |
| :---: | :---: |
| ![PC Exchange, AppleTalk & RAM Disk](docs/screenshots/os755_pcexchange_appletalk_ramdisk.png) | ![MacWeb Sprint 26 @scope, MathML & Web Locks](docs/screenshots/macweb_standards_sprint26.png) |

| Native PowerPC `Space Rocks Vector Arcade (PPC)` — Laser Split & Sparks (80 MIPS) | Native PowerPC `Space Rocks Vector Arcade (PPC)` — Vector Phosphor Trails |
| :---: | :---: |
| ![Space Rocks PPC Dogfight](docs/screenshots/asteroids_ppc_dogfight.png) | ![Space Rocks PPC Wave](docs/screenshots/asteroids_ppc_wave.png) |

| `Modem` CP (`CONNECT 28800`), `Text` CP (`Smart Quotes`) & `Show Clipboard` | MacWeb Standards: `@starting-style`, `field-sizing`, `accent-color`, `Temporal` & `cookieStore` |
| :---: | :---: |
| ![Modem, Text CP & Show Clipboard](docs/screenshots/os755_modem_text_clipboard.png) | ![MacWeb Sprint 25 Starting-Style, Temporal & cookieStore](docs/screenshots/macweb_standards_sprint25.png) |

| Native PowerPC `Falling Blocks Arcade (PPC)` — Ghost Preview, Hold & Next | Native PowerPC `Falling Blocks Arcade (PPC)` — Smart AI 5-Line Clear Rally |
| :---: | :---: |
| ![Falling Blocks PPC Opening](docs/screenshots/blocks_ppc_arcade.png) | ![Falling Blocks PPC AI Rally](docs/screenshots/blocks_ppc_ai_rally.png) |

| QuickTime 2.5 `MoviePlayer` (Boing Globe), `WindowShade` CP & Rolled Titlebar | MacWeb Standards: `@container style()`, `CSS.highlights`, `initial-letter` & `Float16Array` |
| :---: | :---: |
| ![MoviePlayer & WindowShade CP](docs/screenshots/os755_movieplayer_windowshade.png) | ![MacWeb Sprint 24 Style Queries & Highlights](docs/screenshots/macweb_standards_sprint24.png) |

| Native PowerPC `Brick Breaker Arcade (PPC)` — Classic Rally & Sparks | Native PowerPC `Brick Breaker Arcade (PPC)` — Diamond Level (83 MIPS) |
| :---: | :---: |
| ![Brick Breaker PPC Classic](docs/screenshots/breakout_ppc_classic.png) | ![Brick Breaker PPC Diamond](docs/screenshots/breakout_ppc_diamond.png) |

| `Apple Menu Options`, `Easy Access` (`SHIFT` Latch) & `Font Suitcase` Viewer | MacWeb Standards: `-webkit-line-clamp`, `pixelated`, `<input type="date/time">` & ES2025 `Iterator` |
| :---: | :---: |
| ![Apple Menu Options, Easy Access & Fonts](docs/screenshots/os755_applemenu_easyaccess_fonts.png) | ![MacWeb Sprint 23 line-clamp, pixelated, date/time & Iterators](docs/screenshots/macweb_standards_sprint23.png) |

| Native PowerPC `3D Maze Explorer (PPC)` — Catacombs Corridor & 2D Minimap | Native PowerPC `3D Maze Explorer (PPC)` — Tech Base Perspective Fog (81 MIPS) |
| :---: | :---: |
| ![3D Maze PPC Catacombs](docs/screenshots/maze3d_ppc_catacombs.png) | ![3D Maze PPC Tech Base](docs/screenshots/maze3d_ppc_techbase.png) |

| `Desktop Patterns` (12 Color Tiles), `Speech` CP & `Views` Tab | MacWeb Standards: `@counter-style`, Web Audio FFT, `text-emphasis` & `PerfObserver` |
| :---: | :---: |
| ![Desktop Patterns, Speech CP & Views](docs/screenshots/os755_patterns_speech_views.png) | ![MacWeb Sprint 22 @counter-style & Web Audio FFT](docs/screenshots/macweb_standards_sprint22.png) |

| Native PowerPC `Particle Physics Lab (PPC)` — Twin-Arm Spiral Galaxy (512 FPU) | Native PowerPC `Particle Physics Lab (PPC)` — Multi-Stage Aerial Fireworks |
| :---: | :---: |
| ![Particle Physics PPC Galaxy](docs/screenshots/particles_ppc_galaxy.png) | ![Particle Physics PPC Fireworks](docs/screenshots/particles_ppc_fireworks.png) |

| `Color` Control Panel (Gold/Sage), `About This Macintosh` Bars & `SimpleText` | MacWeb Standards: Interactive `<input type="range">` / `color`, `::marker`, `Intl` & ES2025 `Set` |
| :---: | :---: |
| ![Color CP, About Memory Bars & Highlight](docs/screenshots/os755_color_about_highlight.png) | ![MacWeb Sprint 21 Range, Color, ::marker & ES2025](docs/screenshots/macweb_standards_sprint21.png) |

| Native PowerPC `Plasma & Fire Lab (PPC)` — Sunset Multi-Sine Plasma (114 MIPS) | Native PowerPC `Plasma & Fire Lab (PPC)` — Cyberpunk Polar Vortex Tunnel (98 MIPS) |
| :---: | :---: |
| ![Plasma PPC Sunset](docs/screenshots/plasma_ppc_sunset.png) | ![Plasma PPC Cyberpunk Tunnel](docs/screenshots/plasma_ppc_tunnel_cyberpunk.png) |

| `Numbers` Control Panel (Germany), `Startup Items` & Live `Calculator` | MacWeb Standards: CSS `:has()`, `<meter>`, `DOMMatrix`, `CSS.supports` & `tab-size` |
| :---: | :---: |
| ![Numbers CP, Startup Items & Calculator](docs/screenshots/os755_numbers_startup_calc.png) | ![MacWeb Sprint 20 :has(), meters & DOMMatrix](docs/screenshots/macweb_standards_sprint20.png) |

| Native PowerPC `3D Solid Renderer (PPC)` — Lambertian Shaded Torus | Native PowerPC `3D Solid Renderer (PPC)` — Backface-Culled Wireframe Icosahedron |
| :---: | :---: |
| ![3D Solid PPC Shaded Torus](docs/screenshots/cube3d_ppc_torus.png) | ![3D Solid PPC Wireframe Icosahedron](docs/screenshots/cube3d_ppc_icosa_wire.png) |

| `TCP/IP` CP, Custom `Labels` CP & `Get Info` Memory Partition | MacWeb Standards: Live WebVTT Video Captions, `OffscreenCanvas` & `ctx.filter` |
| :---: | :---: |
| ![TCP/IP, Labels & Get Info Memory](docs/screenshots/os755_tcpip_labels_getinfo.png) | ![MacWeb Sprint 19 WebVTT & OffscreenCanvas](docs/screenshots/macweb_standards_sprint19.png) |

| Native PowerPC `Conway's Life Lab (PPC)` — Gosper Glider Gun (351 MIPS) | Native PowerPC `Conway's Life Lab (PPC)` — Random Soup Age Heatmap (320 MIPS) |
| :---: | :---: |
| ![Life PPC Glider Gun](docs/screenshots/life_ppc_glider_gun.png) | ![Life PPC Random Soup Heatmap](docs/screenshots/life_ppc_soup_heatmap.png) |

| `Energy Saver` CP, Saved `SimpleText` Doc, `Synth (PPC)` & App Menu | Native PowerPC `Synth & Oscilloscope (PPC)` (FPU Waveforms & 16-Band FFT) |
| :---: | :---: |
| ![Energy Saver, SimpleText Save & App Menu](docs/screenshots/os755_energy_simpletext_appmenu.png) | ![Synth and Oscilloscope PPC](docs/screenshots/synth_ppc_oscilloscope.png) |

| MacWeb Standards: Dark `color-scheme` Controls, `counters()`, `CompressionStream` & Canvas Gradients/`toBlob` | Native 68000 `MacWeb (68k)` Live 16×16 CSS Hand Cursor (`0xAE10`) |
| :---: | :---: |
| ![MacWeb Sprint 18 Standards](docs/screenshots/macweb_standards_sprint18.png) | ![MacWeb 68k Live CSS Cursor](docs/screenshots/macweb_68k_live_cursor.png) |

| `Sharing Setup`, `Apple System Profiler` & `Chooser` Live Sync | Native PowerPC `MacWeb (PPC)` Live 16×16 CSS Cursor Showcase |
| :---: | :---: |
| ![Sharing Setup & System Profiler](docs/screenshots/os755_sharing_profiler.png) | ![MacWeb PPC Live CSS Cursor](docs/screenshots/macweb_ppc_live_cursor.png) |

| MacWeb Standards: `@property`, `::selection`, `AES-CBC/CTR` & `<select>`/`Option` | `Apple System Profiler` Live Memory Partition Bars |
| :---: | :---: |
| ![MacWeb Sprint 17 Standards](docs/screenshots/macweb_standards_sprint17.png) | ![System Profiler Memory Tab](docs/screenshots/os755_profiler_memory_tab.png) |

| `Apple System Profiler`, `Calculator` Tape, `Key Caps` Option & `about:storage` | Upgraded `QuickDraw (PPC)`: 32-bit `GWorld`, Star Poly, `PixPat` & `AnimatePalette` |
| :---: | :---: |
| ![System Profiler, Calc Tape & Key Caps](docs/screenshots/os755_profiler_calc_keycaps.png) | ![QuickDraw PPC Showcase](docs/screenshots/quickdraw_ppc_showcase.png) |

| MacWeb Standards: `::first-letter` Drop-Cap, Modal `<dialog>` & RFC 5869 `HKDF` | Live Wikipedia `#History` Fragment Anchor Jump |
| :---: | :---: |
| ![MacWeb Sprint 16 Standards](docs/screenshots/macweb_standards_sprint16.png) | ![Wikipedia #History Anchor Jump](docs/screenshots/macweb_wiki_history_anchor.png) |

| `Print...` Dialog, `PrintMonitor` Spool Queue & `Mouse & Keyboard` CP | PowerPC `Palette Manager` Cycling & Direct-Color `OpenCPicture` Replay |
| :---: | :---: |
| ![Print, PrintMonitor & Mouse/Keys](docs/screenshots/os755_print_printmonitor_mousekeys.png) | ![PPC Palette Manager & PICT v2 Direct Replay](docs/screenshots/ppc_palette_and_pictv2.png) |

| MacWeb Standards: CSS Color 4 (`oklch`/`oklab`), `border-image`, `AES-256-GCM` & `Worker` | `Script Editor` (AppleScript Runner) & Nested User Folders |
| :---: | :---: |
| ![MacWeb Sprint 15 OKLCH, AES-GCM & Worker](docs/screenshots/macweb_standards_sprint15.png) | ![Script Editor & Nested Folders](docs/screenshots/os755_script_editor_nested_folder.png) |

| Interactive `Mandelbrot (PPC)` Julia Set Deep Zoom & Palette Cycling | MacWeb Standards: `clip-path: path()`, Filters, Blend Modes, HMAC/PBKDF2 & Tables |
| :---: | :---: |
| ![Mandelbrot PPC Julia Zoom](docs/screenshots/mandelbrot_ppc_julia_zoom.png) | ![MacWeb Sprint 14 Filters, ClipPath & HMAC](docs/screenshots/macweb_standards_sprint14.png) |

| Native PowerPC Styled TextEdit & Pop-Up Menu CDEF (`1008..1023`) | Even-Odd Scanline Polygons & `PICT v2` Vector Opcodes (1/8/16/32-bit) |
| :---: | :---: |
| ![PowerPC Styled TextEdit & Pop-Up CDEF](docs/screenshots/ppc_styled_te_popup.png) | ![Even-Odd Polygons & PICT v2](docs/screenshots/evenodd_polygons_pict_v2.png) |

| Color `MacPaint` (16 Colors, Flood Fill, Undo) & Finder Inline Rename | Authentic Mac OS 7.5.5 `Empty Trash` Confirmation Modal |
| :---: | :---: |
| ![Color MacPaint & Finder Rename](docs/screenshots/os755_macpaint_newfolder_rename.png) | ![Empty Trash Confirmation Dialog](docs/screenshots/os755_empty_trash_dialog.png) |

| MacWeb Standards: HTML5 Drag & Drop Kanban, IndexedDB, SHA-256 & 3-Col Layout | Native PowerPC `MacWeb (PPC)` Inline Find (`Cmd+F`) & Bookmarks Menu |
| :---: | :---: |
| ![MacWeb Sprint 13 Drag & Drop, IndexedDB & SHA-256](docs/screenshots/macweb_standards_sprint13.png) | ![MacWeb PPC Find & Bookmarks](docs/screenshots/macweb_ppc_find_bookmarks.png) |
| `SimpleText` PlainTalk Speech, Style, Find Bar & Finder View-by-Kind | Classic Mac Screen Saver (`Paper Planes` / `Starfield` / `Bouncing Macs`) |
| :---: | :---: |
| ![SimpleText Speech & Finder View](docs/screenshots/os755_simpletext_finder_viewbykind.png) | ![Classic Mac Paper Planes Screen Saver](docs/screenshots/os755_screensaver_paper_planes.png) |

| MacWeb Standards: CSS `@layer`, `prefers-color-scheme: dark`, `Path2D` & Streams | Native PowerPC `Raytracer (PPC)` (Real-Time 32-bit FPU Chrome Raytracer) |
| :---: | :---: |
| ![MacWeb Sprint 12 Dark Mode & Path2D](docs/screenshots/macweb_standards_sprint12_dark.png) | ![Raytracer PPC 32-bit FPU](docs/screenshots/raytracer_ppc.png) |

| Classic Mac `Map` DA & `Macintosh Guide` Red Coach-Mark | Embedded `MacWeb 7.5` Syntax-Highlighted `View Page Source (Cmd+U)` |
| :---: | :---: |
| ![Map DA & Macintosh Guide](docs/screenshots/os755_map_macguide.png) | ![MacWeb View Page Source](docs/screenshots/os755_macweb_viewsource.png) |

| MacWeb Standards: `text-shadow`, `accent-color`, `mask-image` & Web Components | Native PowerPC `MacWeb (PPC)` with Folder Tabs & Reader Mode |
| :---: | :---: |
| ![MacWeb Sprint 11 Standards](docs/screenshots/macweb_standards_sprint11.png) | ![MacWeb PPC Tabs & Reader](docs/screenshots/macweb_ppc_tabs_reader.png) |

| `SimpleSound` Synth Recorder & `Disk First Aid` HFS Verifier | MacWeb Standards: `@container`, `conic-gradient`, Nesting, Popover & CSSOM |
| :---: | :---: |
| ![SimpleSound & Disk First Aid](docs/screenshots/os755_simplesound_diskfirstaid.png) | ![MacWeb Sprint 10 Standards](docs/screenshots/macweb_standards_sprint10.png) |

| Embedded `MacWeb 7.5` Reader Mode & Persisted Bookmarks | 16/32-bit Direct Color QuickDraw (`Bayer Dither`) & PowerPC `DrawSprocketLib` |
| :---: | :---: |
| ![MacWeb Reader & Bookmarks](docs/screenshots/os755_macweb_reader_bookmarks.png) | ![Direct Color QD & DrawSprocketLib](docs/screenshots/direct_color_qd_drawsprocket.png) |

| `Jigsaw Puzzle` DA, `Launcher` Palette & `Date & Time` Clock | Tabbed Embedded `MacWeb 7.5` (Classic Folder-Tab Strip) |
| :---: | :---: |
| ![Jigsaw Puzzle, Launcher & Date/Time](docs/screenshots/os755_jigsaw_launcher_datetime.png) | ![Tabbed Embedded MacWeb 7.5](docs/screenshots/os755_macweb_tabbed_browsing.png) |

| MacWeb Standards: `@keyframes`, Logical CSS, `color-mix()`, `<template>` & Shadow DOM | Native PowerPC `Graphing Calculator (PPC)` (Live 3D FPU Surface) |
| :---: | :---: |
| ![MacWeb Sprint 9 Standards](docs/screenshots/macweb_standards_sprint9.png) | ![Graphing Calculator PPC 3D FPU](docs/screenshots/graphcalc_ppc_3d_surface.png) |

| `AppleCD Audio Player`, `Views` Control Panel & Desktop `Text Clipping` | MacWeb Standards: `@supports`, `transition`, Canvas Text/ImageData, SVG Blur & XHR |
| :---: | :---: |
| ![AppleCD, Views CP & Text Clipping](docs/screenshots/os755_applecd_clipping_views.png) | ![MacWeb Sprint 8 Standards](docs/screenshots/macweb_standards_sprint8.png) |

| Small Icons Finder View & `Erase Disk...` Confirmation Dialog | Mac OS 7.5.5 Startup Extension Parade (`Shift` = Extensions Off) |
| :---: | :---: |
| ![Small Icons & Erase Disk](docs/screenshots/os755_erase_disk_small_icons.png) | ![Mac OS 7.5.5 Boot Extensions](docs/screenshots/os755_boot_extensions.png) |

| Widescreen `1440×900` Desktop, Extensions Manager & Control Strip | Edge-to-Edge `1440×900` Immersive Mode (` → Exit Immersive Mode`) |
| :---: | :---: |
| ![Extensions Manager & Modular Control Strip](docs/screenshots/os755_extensions_control_strip.png) | ![Immersive MacWeb PPC 1440x900](docs/screenshots/macweb_ppc_1440x900_immersive.png) |

| `1280×800` Desktop with ` → Extensions Manager` & Immersive Exit | CSS3 `backdrop-filter: blur()`, `mix-blend-mode`, `Blob`/`ObjectURL` & Media API |
| :---: | :---: |
| ![Immersive Apple Menu](docs/screenshots/os755_immersive_apple_menu.png) | ![MacWeb Sprint 7 Standards](docs/screenshots/macweb_standards_sprint7.png) |

| Mac OS 7.5.5 Hi-Res Desktop (`1024×684` Daily Driver) | Key Caps, Alarm Clock, 3-Tab Control Panels & Text Highlighting |
| :---: | :---: |
| ![Mac OS 7.5.5 Hi-Res Desktop](docs/screenshots/desktop_hires_1024x684.png) | ![Mac OS 7.5.5 Desk Accessories](docs/screenshots/os755_desk_accessories.png) |

| Scrapbook, Recent Apps Submenu, Finder Tree & Sound Controls | MacWeb Standards: CSS `@layer` & `light-dark()` Light Mode |
| :---: | :---: |
| ![Scrapbook, Finder Outline & Sound](docs/screenshots/os755_scrapbook_finder_tree.png) | ![MacWeb Sprint 12 Light Mode](docs/screenshots/macweb_standards_sprint12_light.png) |

| Chooser, Marquee Multi-Select, 6-Color Stickies & PPC Apps | Embedded MacWeb 7.5 (`Reload` + Inline Find-in-Page `Cmd+F`) |
| :---: | :---: |
| ![Chooser, Marquee & Stickies](docs/screenshots/os755_chooser_marquee_stickies.png) | ![Embedded MacWeb Find-in-Page](docs/screenshots/os755_embedded_web_find.png) |

| Live 8×8 Desktop Pattern Editor & `Cmd+L` Embedded MacWeb | Authentic Mac OS 7.5.5 Shut Down Screen |
| :---: | :---: |
| ![Live 8x8 Pattern Editor](docs/screenshots/os755_pattern_editor.png) | ![Mac OS 7.5.5 Shut Down](docs/screenshots/os755_shutdown_screen.png) |

| Native PowerPC `MacWeb (PPC)` (URL Highlight, Caret & I-Beam) | Native 68000 `MacWeb (68k)` (Editable URL Bar & Highlight) |
| :---: | :---: |
| ![MacWeb PPC Native](docs/screenshots/macweb_ppc_native.png) | ![MacWeb 68k URL Highlight](docs/screenshots/macweb_68k_url_highlight.png) |

| Native PowerPC `Mandelbrot (PPC)` (IEEE-754 FPU Showcase) | Zero-Bloat Web `<video>`/`<audio>`, GIF, CSS `var()` & Input Highlight |
| :---: | :---: |
| ![Mandelbrot PPC](docs/screenshots/mandelbrot_ppc.png) | ![MacWeb Video & Input Highlight](docs/screenshots/macweb_video_and_input_highlight.png) |

| QuickDraw Styled Text (Bold, Italic, Outline, Drop Shadow) | QuickDraw PICT v2 Recording (`OpenCPicture` → `DrawPicture`) |
| :---: | :---: |
| ![Styled QuickDraw Text](docs/screenshots/styled_quickdraw_ppc.png) | ![PICT v2 Recording Replay](docs/screenshots/pict_v2_recording_ppc.png) |

| Macintosh Repository (Classic Mac Detection + Full Tiled Pattern) | Live Wikipedia in MacWeb (`litehtml` + `QuickJS` + TrueType) |
| :---: | :---: |
| ![Macintosh Repository Classic Mac](docs/screenshots/macweb_macrepo_classic.png) | ![Wikipedia in MacWeb](docs/screenshots/macweb_wikipedia.png) |

| MacWeb Standards: Find Bar, `<iframe>`, Canvas 2D `toDataURL` & SVG | MacWeb Standards: CSS `clamp()`, `aspect-ratio`, Wavy Underlines & `<datalist>` |
| :---: | :---: |
| ![MacWeb Canvas & SVG](docs/screenshots/macweb_standards_canvas_svg.png) | ![MacWeb CSS3 & DOM APIs](docs/screenshots/macweb_standards_css_dom.png) |

| Classic `512×342` Color Mode | Classic `512×342` 1-bit Monochrome Mode |
| :---: | :---: |
| ![Mac OS 7.5.5 Desktop](docs/screenshots/desktop_os755.png) | ![Monochrome Desktop](docs/screenshots/desktop_mono.png) |

| MacWeb Browser (`litehtml` + `QuickJS`, Native 68000) | QuickDraw Showcase (Native 68000 Code) |
| :---: | :---: |
| ![MacWeb 68k Browser](docs/screenshots/browser_68k.png) | ![QuickDraw 68k](docs/screenshots/quickdraw_68k.png) |

---

## Verified Real Classic Macintosh Software Compatibility

ClassicMac unpacks `.sit` (StuffIt 1.5–5.0, including LZ/Huffman/Arsenic), `.hqx` (BinHex 4.0), `.bin` (MacBinary I–III), `.dsk`/`.img`/`.moof` (HFS, MFS, Disk Copy 4.2, Disk Copy 6.x NDIF `bcem`+ADC, Applesauce `.moof` GCR), and `.rsrc` directly and runs real commercial and shareware Classic Mac applications:

| Application | Architecture | Verified Gameplay & Subsystem Coverage | Avg Frame Time (`60 FPS` = `16.67 ms`) |
| :--- | :--- | :--- | ---: |
| **DinoPark Tycoon 1.1** (MECC) | Motorola 68020 | Full playable loop: Title → Bank Loan → Dino City → Real Estate → General Store Catalog → Dino Store → Dino Guide → Isometric Park View + live 68k `MDRV #11` music + `'snd '` SFX + persistent Save/Old Game reload | **`0.46–1.70 ms/f`** (~222 MIPS) |
| **Wolfenstein 3D 1.0.2** (id / MacPlay) | **PowerPC** & **68020** (Fat Binary) | Live 256-color 3D Level 1-1 raycasting, full ADB keyboard movement/door-open/fire, scenario picker, MACE 3:1/6:1 SFX, and **bi-directional Mixed Mode (`PPC ↔ 68k`)** running 68k `MDRV #11` music from the PowerPC binary! | **`2.30 ms/f` PPC** (~312 MIPS) / **`0.46 ms/f` 68k** (~161 MIPS) |
| **Speedometer 4.02** | **PowerPC** & **68020** (Fat Binary) | Full Power Mac 8100/80 emulation; all 4 benchmark suites pass (**6.73 billion** live PPC instructions: CPU `24.6×`, Graphics `12.1×`, Math `2,674×`, 8-bit Color QD `30.7×` Quadra 605) + System Comparison bar charts | **`<0.001 ms/f`** idle / **406–466 MIPS** peak |
| **Shufflepuck Café 1.0** (Brøderbund) | Motorola 68000 | Self-decrypting `CODE 4` loader, animated rain spaceport intro, crisp B&W Aliens Café Bar opponent select, live 3D air-hockey rallies, and live Classic `.Sound` (`ioRefNum = -4`) ambience & SFX | **`0.051 ms/f`** (~157 MIPS) |
| **MacPaint 2.0** (Claris) | Motorola 68000 | Splash screen, `"“Untitled-1” at 100%"` MacRoman window, interactive 68k custom `MDEF` tear-off **Tools** & **Patterns** floating palettes (`WDEF #34`), and live canvas drawing | **`0.002 ms/f`** idle |
| **Glider PRO** (John Calhoun, 1994) | **PowerPC** & **68020** (Fat Binary) | StuffIt 5 extraction (`3.45 MB` rsrc), native PPC & 68k 256-color Room 250 `"Come As You Are"` / `Slumberland` flying gameplay with pixel-perfect 1-bit `CopyMask` sprites, vents, chimes & score | **`191M` PPC / `14.9M` 68k** live |
| **Marathon Demo 1.2** (Bungie, 1994) | **PowerPC** | Smooth hardware RAMDAC fade-in → `"Accelerated for Power Macintosh"` splash → main menu → **live 3D first-person gameplay** on the U.E.S.C. Marathon (`.44 Magnum`, 15m motion sensor, terminal, 0 missing imports) | **`1.22B` insns** live |
| **The Ultimate DOOM PPC** (id Software / GT Interactive) | **PowerPC** | NDIF Disk Copy 6 (`bcem` + ADC) `.img.bin` unpack + 64 MB 32-bit `EXT_RAM`: full-screen title art → melt-wipe skill menu → **live 640×480 3D E1M1 Hangar gameplay** (`0` missing imports) | **Live 3D PPC** (`miss=0`) |
| **DOOM I 1.0 PPC** (id Software, 1994) | **PowerPC** | StuffIt extraction + 64 MB 32-bit `EXT_RAM` + CFM `SndSoundManagerVersion` hidden-`r3` ABI: splash → full-screen title → **live 640×480 3D E1M5 gameplay** (`0` missing imports) | **Live 3D PPC** (`miss=0`) |
| **Warcraft: Orcs & Humans PPC** (Blizzard) | **PowerPC** | Pre-launch dialog → full-color Blizzard main menu (`Start a new game`) → **live 640×480 256-color RTS combat** with minimap, footmen, archers, grunts & spearmen (`0` missing imports) | **Live RTS PPC** (`miss=0`) |
| **Star Wars: Dark Forces Demo PPC** (LucasArts) | **PowerPC** | `GetMemFragment` in-RAM PEF loading + **genuine cooperative stack-switching `ThreadsLib`**: Mon Mothma mission briefing → **live 3D first-person Imperial corridor gameplay** (Bryar pistol, shield/health/ammo HUD, sliding blast doors, `0` missing imports) | **Live 3D PPC** (`miss=0`) |
| **Warcraft II: Tides of Darkness PPC** (Blizzard) | **PowerPC** | POWER/MPC601 `mul`/`div`/`divs`, `SetupSndHeader`, Palette Manager `0`/`255` slot reservation & `0x3E84` buttons: `General Advanced` dialog → `I. Hillsbrad` briefing book → **live 640×480 256-color Hillsbrad RTS** (Town Hall, Farm, Knight, Ballista, Peasant, jet-black fog-of-war & minimap) | **Live RTS PPC** (`miss=0`) |
| **Civilization II PPC Demo** (MicroProse / MacSoft) | **PowerPC** | 202-file StuffIt 5 unpack + relative colon VFS & `HSetVol`/`PBSetFPosSync`: `English` → `MacSoft®`/`VARCON` intro → embossed `IN OMNIA PARATUS` medallion → **live `Civilization II` main menu & full `Kingdom View Orders Advisors World Civilopedia` menu bar** (`0` missing imports) | **Live PPC** (`miss=0`) |
| **Brickles Pro PPC** | **PowerPC** | **Live playable 256-color brick-breaker** with paddle, ball, score & sound controls (`0` missing imports) | **Live PPC** (`miss=0`) |
| **SoundApp PPC** (Norman Franke) | **PowerPC** | `Gestalt('fs  ')`, `AEObject*`, `MovePortTo`/`PortSize` → live `File Edit Options Convert` menus, `Information` & `Controls` windows (`0` missing imports) | **Live PPC** (`miss=0`) |
| **Spaceward Ho! 4.0.5 & 3.0.1** (Delta Tao) | **PowerPC** & **68020** (Fat Binary) | Live-stack `AEProcessAppleEvent`, `WindowRecord.nextWindow` RAM sync, interactive `ModalDialog` `editText`: splash → Create New Galaxy → Player Name → ServerWindow → **live 256-color Galaxy Map** (PPC & 68k; plus 3.0.1 68k) | **Live PPC & 68k** (`miss=0`) |
| **Duke Nukem 3D PPC**, **GraphicConverter 4.2.1 PPC**, **Quake 1 Mac Demo PPC**, **Virtual Wings Pro PPC** | **PowerPC** | Clean extraction & launch into pre-launch/credits/splash dialogs & menus (`0` missing CFM imports) | **`miss=0`** |
| **SimCity 1.11** (Maxis, 1989) | Motorola 68000 (`--mono --classic-res`) | HFS 800 KB auto-launch, all 8 scenarios (`San Francisco 1906` .. `Rio 2047`), live procedural terrain generator (`Generate New Terrain` / `Use This Map`) | **`9.05M` insns** live |
| **Scarab of RA 1.4** (Rick Holzgrafe, 1987) | Motorola 68000 | HFS auto-launch, full 3D first-person lantern pyramid corridor, movement pad, `News`/`Inventory` windows, `Prestige`/`Gold`/`Health`/`Hunger` HUD | **`506K` insns** live |
| **Klondike 7.7.1** (Michael Casteel) | **PowerPC** & **68020** (Fat Binary) | StuffIt 5 Fat binary: native PowerPC `'cfrg'` sub-fragment (`KlondikeX`) + authentic `'NFNT'` suit pips & inverted ranks → **pixel-perfect live 256-color Solitaire table** (also verified 68k via `--arch 68k`) | **Live PPC & 68k** (`miss=0`) |
| **Prince of Persia** (Brøderbund, 1992) | Motorola 68020 | 256-color `Persia(COLOR)` (`_QD32`, `activateEvt`, `_SndDoCommand`/`_SndDoImmediate`, resident `VBLQueue` sentinel): palace intro → **live Level 1 dungeon gameplay** (torches, potions, iron gate, `60 MINUTES LEFT`, zero `DebugStr`) | **`41.6M` insns** live |
| **Beyond Dark Castle** (Silicon Beach, 1987) | Motorola 68000 | Sub-launches `'dc2d'` `BDC Data A` via `_Launch` (`$A9F2`) → iconic 1-bit castle title → `Scores of Merit` → live castle hall with prince & burning torches | **`404M` insns** live |
| **Tetris** (Spectrum HoloByte) | Motorola 68020 | `_SetFontLock` (`$A903`) + authentic `_InverRgn` (`$A8D5`), 256-color St. Basil's Cathedral splash → **live falling tetromino gameplay** | **`77.1M` insns** live |
| **Oh No! More Lemmings** (Psygnosis) | Motorola 68020 | 256-color Psygnosis logo → main menu → `LETS GO!` → `Level 1 Down And Out Lemmings` briefing → **live Level 1 gameplay** (lemmings walking, skill bar, minimap, timer) | **`22.2M` insns** live |
| **MacWrite 4.5** (Apple) | Motorola 68000 | `_SpaceExtra` (`$A88E`), crisp 1-bit `File Edit Search Format Font Style` menu bar + `Untitled` document window with scrollbars | **`60.9M` insns** live |
| **Super ResEdit 2.1.3** (Apple) | Motorola 68020 | Bit-exact StuffIt LZW unpack, `pbSetVol` WD restoration, and live `TopMapHndl`/`SysMapHndl` resource map chain; `Cmd+O` opens **`ResEdit Preferences`** live resource picker (`FILE`, `GNRL`) | **`627K` insns** live |
| **Battle Chess** (Interplay, 1991) | Motorola 68000 | HFS 3.67 MB auto-launch → title screen → **live 3D isometric chessboard** with all 32 pieces & `File Edit Move Settings Level Modem` menus | **`12.1M` insns** live |
| **Airborne!** (Silicon Beach, 1985) | Motorola 68000 | Toolbox auto-pop (`0xAC6E _InitGraf`), full iconic 1-bit chopper/tank/paratrooper title screen | **`181.5M` insns** live |
| **Shadowgate** (ICOM Simulations, 1987) | Motorola 68000 | DiskCopy 4.2 `.dc42` MFS + `_NewString` (`$A906`), iconic 1-bit dragon/knight/Grim Reaper title screen | **`413M` insns** live |
| **Strategic Conquest 3.01** (Delta Tao, 1990) | Motorola 68000 | StuffIt 5 unpack, title screen + interactive `Choose a Game Setup:` dialog (skill scrollbar, 1P/2P/AppleTalk) & menus | **`438K` insns** live |
| **Solitaire Till Dawn 4.0.1** | Motorola 68020 | 46-file StuffIt 5 unpack, vibrant 256-color `"Ace The Card Shark"` splash → `FREE DEMO` dialog & MacRoman `Décor` menus | **`7.1M` insns** live |
| **Sid Meier's Civilization 1.0.7** (MicroProse) | Motorola 68020 | HFS 6.23 MB auto-launch, crimson `"A MicroProse Presentation"` intro & full `Orders Advisors World Civilopedia City` menus | **`27.5M` insns** live |
| **SimCity 2000 1.1** (Maxis, 1993) | Motorola 68020 | `_StdBits` (`$A8EB`): Maxis splash → `New City` dialog → `New City Courier` → **live 256-color isometric city** with river, lakes, forests, cliffs, full tool palette, RCI bars & `Feb 1900 <New City> $20,000` | **`48.6M` insns** live |
| **Ultima III 1.3 & 1.4.2** (Origin / LairWare) | Motorola 68020 | `_GetMCInfo` (`$AA61` `MCTableHandle`) & `CurResFile` font scoping: **live 256-color party vs green dragon** (`1.3`) & **animated 256-color `EXODUS: Ultima III` map** (`1.4.2`, plus Editor 1.0d6) | **`5.2M–7.0M` insns** live |
| **The Oregon Trail** (MECC) | Motorola 68000 | Full interactive flow: covered-wagon title → party naming → Matt's General Store → **live `April 1, 1848` Independence Courthouse & wagon trail** (`Map`/`Guide`/`Status`/`Hunt`) | **`2.66M` insns** live |
| **Shanghai** (Activision, 1986) | Motorola 68000 | Synthetic ROM `RTE` sentinel (`0x14000`) + custom pre-FOND `'FONT'` `1536/1548` glyph renderer: **100% authentic 144-tile Mahjong pyramid** (Bamboo, Characters, Dots, Winds, Dragons, Seasons) | **Live 1-bit** |
| **Dark Castle 1.0 & 1.2** (Silicon Beach, 1986) | Motorola 68000 (`--mono`) | Applesauce `.moof` GCR + `BufPtr = ScrnBase` + `CurPageOption (0x0936) = 0x8000`: iconic 1-bit castle/moon/vulture title → **live Great Hall gameplay** (`SCORE`, `ROCKS 60`, `LIVES`) | **`221M` insns** live |
| **Maelstrom 1.0** (Ambrosia Software) | Motorola 68020 | Smart multi-`APPL` auto-launch: **live 256-color asteroid arcade gameplay** (ship, thruster, spinning asteroids, `x3` pickups, `Wave: 1`) | **`171M` insns** live |
| **Glider+ 3.1.2** (John Calhoun) | Motorola 68000 | **Live 1-bit flying gameplay** (paper glider soaring over vents & furniture) + High Scores | **`63K` insns** live |
| **Lemmings Demo** (Psygnosis) | Motorola 68020 | Full 256-color Psygnosis owl intro → **live 256-color main menu** (`LETS GO!`, `NEW LEVEL`, `FUN`, scrolling ticker) | **`174M` insns** live |
| **Lode Runner** (Brøderbund, 1984) | Motorola 68000 | MFS floppy auto-launch, crisp 1-bit `File Editor Game Options Scores` menu bar & `High Scores - Lode Runner` window | **`53K` insns** live |
| **Musical Space Invaders 2.0** | Motorola 68020 | `_DeviceLoop` (`$ABCA`) Pascal callback dispatch: demo dialog → live musical staff screen (`File View Web` menus) | **`47.2M` insns** live |
| **Pathways into Darkness Demo** (Bungie, 1993) | Fat Binary | Full-color chrome-gradient Bungie splash screen & `File Edit Actions Windows` menu bar | **Live Splash** |

---

## How ClassicMac Avoids Proprietary Apple ROMs (Clean-Room HLE)

Traditional Classic Mac emulators (Mini vMac, Basilisk II, SheepShaver) emulate low-level motherboard hardware and require a copyrighted Apple Macintosh ROM image plus a System Software disk image to boot.

ClassicMac uses **clean-room High-Level Emulation (HLE)** for both Motorola 68k and PowerPC architectures:

1. **Dual Real CPU Cores (Motorola 68020 & PowerPC G3)**:
   - **68000/68020 Core (`src/m68k.cpp`)**: Full 68020 instruction set (`MUL/DIV.L`, `BFEXTU`/`BFINS`, scaled indexed EAs, `PACK`/`UNPK`) with computed-goto fast dispatch (**319–352 MIPS** on synthetic loops), 24-bit big-endian Mac memory map, Low-Memory Globals (`$0000–$0FFF`), and `CODE 0` Jump Table Segment Loader.
   - **PowerPC 32-bit Big-Endian Core (`src/ppc.cpp`, `src/pef_loader.cpp`)**: Real PEF/CFM loader (`'cfrg'` resource + data fork containers, Fat binary auto-detection), PowerPC integer + IEEE-754 FPU O(1) fast-path loop (**350–466 MIPS**), and CFM import stub dispatch (`InterfaceLib`, `ControlsLib`, `WindowsLib`, `MenusLib`, `DialogsLib`, `SoundLib`, `DrawSprocketLib`, `StdCLib`, `MathLib`).
   - **Bi-Directional Mixed Mode Manager (`PPC ↔ 68k`)**: PowerPC apps seamlessly call 68k `RoutineDescriptor` / `ProcPtr` callbacks (e.g., Wolfenstein 3D's 68k `MDRV #11` synth) across `kPascalStackBased`, `kCStackBased`, and `kRegisterBased` `ProcInfo` conventions, and 68k code can invoke PPC Routine Descriptors via `0xAAFE`.
2. **Clean-Room Mac OS 7.5.5 Toolbox, Color QuickDraw & Sound**:
   - **8-bit Indexed Color QuickDraw (`src/color_qd.cpp`, `src/pict_decoder.cpp`)**: Full `CGrafPort`, `PixMap`, `GDevice`, `Palette Manager`, `PICT` v1/v2 (`PackBitsRect`, `DirectBitsRect`, `OpColor`, regions, polygons), and SIMD-friendly fast blitters (`CopyBits`, `CopyMask`, `CopyDeepMask`).
   - **Audio Engine (`src/mac_audio.cpp`)**: 44.1 kHz SDL2 PCM mixer supporting startup chime, `SysBeep`, `'snd '` Format 1/2 (`stdSH`/`extSH`/`cmpSH`), clean-room MIT **Apple MACE 3:1 (`Exp1to3`) & 6:1 (`Exp1to6`)** decompression, continuous **`SndPlayDoubleBuffer`** 68k/PPC streaming callbacks, and Classic `.Sound` (`ioRefNum = -4`) `FFSynthRec`/`SWSynthRec`.
   - **Virtual HFS & Multi-File Resource Manager (`src/mac_vfs.cpp`, `src/sane_fp.cpp`)**: Full HFS/FCB/WD/FSSpec/FindFolder filesystem, Standard File (`SFPutFile`/`SFGetFile`/`StandardPutFile`/`StandardGetFile`), optional full-tree host persistence (for interactive saves & preferences), and 80-bit SANE extended floating-point (`Pack4`/`Pack5`).
3. **Zero Proprietary Apple Code**: Finder 7.5.5, WindowShade, Control Strip, MacRoman `0x00–0xFF` bitmap fonts (Chicago 12, Geneva 9, Monaco 9), and Desk Accessories are implemented from scratch in C++.

---

## Features

- **Zero ROM / Zero Setup, `--single-app` Mode & Universal Drag-and-Drop**: Launch straight into Mac OS 7.5.5, pass `--open <archive-or-disk>` (or drag-and-drop any `.sit`, `.dsk`/`.img`/`.hfv`, `.bin`, PEF, or ELF32 PPC binary onto the executable icon or live window) to immediately launch a Classic Mac app, or pass `--single-app` / `--app` to run a single Classic Mac app standalone without booting Finder or host chrome (`Ctrl+Shift+M` toggles host menus).
- **Portable Bare-Metal ClassicMac OS (`baremetal/`)**: Platform-agnostic bare-metal kernel (`baremetal/kernel/`, `baremetal/include/bm/hal.h`) with an interactive **Sandboxed App Launcher** running the real ClassicMac core with **zero host OS** and **preemptive hardware timer + exception fault `AppSandbox` isolation** (frozen or crashing single-process Mac apps are preempted/unwound cleanly with zero kernel panic). Ships **4 live, boot-verified Board Support Packages**:
  - **`pc_x86_64`**: Generic x86_64 PC / Multiboot1 / Bochs VBE (`make baremetal-qemu`)
  - **`uefi_mac_x86_64`**: Real **Intel Mac / MacBook PE32+ UEFI `BOOTX64.EFI`** with GOP LFB + `ExitBootServices()` + 4-level paging guard page (`make baremetal-uefi-qemu`)
  - **`ofw_ppc`**: Real **Apple PowerPC G3/G4/G5 Open Firmware** with **ZERO PowerPC emulation** (`src/ppc.cpp` is not even compiled or linked; native PowerPC code runs directly on host silicon while legacy 68020 apps run via `src/m68k.cpp`, verified live on QEMU `mac99` G3 & G4 via `make baremetal-ppc-qemu`!)
  - **`rpi_aarch64`**: Real **Raspberry Pi 3B/4B 64-bit ARM AArch64 `kernel8.img`** with VideoCore Property Mailbox FB, EL1 39-bit MMU guard page, and 100 Hz ARM Generic Timer (`make baremetal-rpi-qemu`)
  - See also the complete **[Real-World 68k & PowerPC Implementer's Opcode Reference](docs/OPCODE_REFERENCE.md)**.
- **MacWeb Modern Retro Browser (1996 Netscape Navigator 3.0 Chrome + `litehtml` + `QuickJS-ng` + Native `youtube.ca`)**:
  - Styled with authentic clean-room **1996 Netscape Navigator 3.0 chrome** across standalone, OS-embedded, and Real-Mac builds — tall 3D beveled platinum buttons with colorful 16×16 pixel-art icons (`Back`, `Forward`, `Home`, `Reload`, `Images`, `Bookmarks`/`Print`, `Find`, `Stop`), animated 36×36 starry midnight-navy throbber emblem, sunken `Location:` bar, slim Directory/Quick-Links bar, and recessed bottom status bar with golden HTTPS / broken HTTP Security Key.
  - Renders modern HTTPS pages including **native `youtube.ca` / `youtube.com` `ytInitialData` progressive search/home/watch cards & thumbnails in Mode 3**, clean DuckDuckGo HTML, GitHub, Hacker News, Macintosh Repository in authentic Classic Mac mode, Wikipedia with live `#fragment` anchor jumping & `scroll-margin-top`, Google, and Wikimedia video with TrueType anti-aliased fonts (`stb_truetype`) + full MacRoman bitmap fallback, inline SVG (`<radialGradient>`, `<clipPath>`, `<use>`, `<text>`, `stroke-dasharray`, `fill-rule="evenodd"`, `<feGaussianBlur>`, `<feDropShadow>`), **clean-room HTML5 MathML Core (`<math>`, `<mfrac>`, `<msup>`, `<msub>`, `<msubsup>`, `<msqrt>`, `<mroot>`, `<mrow>`, `<mi>`, `<mn>`, `<mo>`)**, HTML5 `<canvas>` 2D & **`OffscreenCanvas`** (`ctx.filter`, `resetTransform`/`getTransform` returning `DOMMatrix`, `isPointInPath`/`isPointInStroke`, `Path2D`, `clip()`, `shadowBlur`, all 22 `globalCompositeOperation` modes, `roundRect`, `createLinearGradient`, **`createRadialGradient`**, **`createConicGradient`**, **`createPattern`**, **`toBlob("image/png")`/`convertToBlob()`**, `drawImage`, `toDataURL`, `fillText`/`strokeText`/`measureText`, `arcTo`/`ellipse`, `getImageData`/`putImageData`, `setLineDash`), zero-bloat `<video>`/`<audio>` playback with interactive scrub-bar dragging, **`<track kind="subtitles">` WebVTT parser + live video caption overlay + `TextTrack`/`VTTCue`/`cuechange` JS API** & `HTMLMediaElement` JS API, **HTML5 Drag & Drop (`draggable`, `DataTransfer`, pointer drag/drop)**, **live `[title]` / `<abbr title>` hover tooltip pills**, HTML5 Form Validation (`required`/`pattern`/`min`/`max`/`checkValidity()`, **`form.reset()`/`requestSubmit()`**, `<input type="number">` spinner, **`<input type="date">`/`<input type="time">` with `.valueAsDate`/`.valueAsNumber`**, **interactive draggable `<input type="range">` sliders + `<input type="color">` swatch picker + `<output>`**, **`HTMLSelectElement`/`new Option()`**, **visual `<meter>` optimum/suboptimal/critical gauges & `<progress>` bars**, **automatic dark `color-scheme` form control theming**), exclusive `<details name>` accordions, **HTML Popover API**, **Modal & Non-Modal `<dialog>` (`show()`/`showModal()`/`close(returnValue)`, `::backdrop` & `Esc` cancel)**, `<template>` & **Web Components (`customElements.define` + `attachShadow`/`<slot>`)**, `<iframe>`, `<datalist>`, `contenteditable`, CSS **`clip-path` shapes (`inset(round ...)` / `circle()` / `ellipse()` / `polygon()` / `path()`)**, **gradient `<dialog>::backdrop`**, **`scroll-behavior: smooth` & `overscroll-behavior`**, **`text-wrap: balance` / `pretty`**, **elliptical `border-radius` (`X / Y`) & `dashed`/`dotted`/`double` rounded outlines**, **`@media (hover)` / `(pointer)` / `(aspect-ratio)`**, **`color-mix()` across `oklch`/`oklab`/`lab`/`lch`/`hsl`/`srgb-linear`**, **CSS Relative Color Syntax (`rgb(from ...)` / `hsl(from ...)`)**, **dynamic viewport & typography units (`dvh`/`dvw`/`svh`/`svw`/`lvh`/`lvw`/`vmin`/`vmax`/`ch`/`ex`/`lh`/`rlh`)**, **`background-clip: text` continuous whole-line gradient typography**, **`-webkit-text-stroke` / `text-stroke` outlined display type**, **rounded `outline` following `border-radius`**, **CSS Trig & Math functions (`sin`/`cos`/`tan`/`asin`/`acos`/`atan`/`atan2`/`sqrt`/`pow`/`hypot`/`log`/`exp`/`abs`/`sign`/`mod`/`rem`/`round`/`pi`/`e`)**, **`@scope (<root>) to (<limit>)` donut scoping**, **`@starting-style`**, **`field-sizing: content` auto-growing inputs/textareas**, **Container Style Queries (`@container style(--var: val)`)**, **CSS Custom Highlight API (`Highlight`/`CSS.highlights`/`::highlight()`)**, **`text-decoration-style: double/dotted/dashed/wavy`**, **`initial-letter` drop caps**, **`content-visibility: hidden`**, **`-webkit-line-clamp` / `line-clamp` multi-line ellipsis**, **`image-rendering: pixelated` / `crisp-edges` nearest-neighbor scaling**, **`&shy;` soft hyphens**, **`text-align-last`**, **`@counter-style` (all 6 systems + `prefix`/`suffix`/`pad`)**, **`caret-color`**, **`text-emphasis` (`dot`/`circle`/`triangle`/`sesame`)**, **`:has()` relational pseudo-class (live `input:checked` re-styling!) & `:nth-child(An+B of S)`**, **`::marker` color/font/content styling**, **`scroll-snap-type`/`scroll-snap-align` + `scrollTo`/`scrollBy`**, **`tab-size`**, **`@property` initial-value fallback**, **`::selection` custom highlight colors**, **nested CSS `counters(name, sep[, style])`**, **overflow sub-container `scrollTop`/`scrollLeft`/`scrollHeight`/`clientHeight`**, **`place-items`/`place-content`/`place-self` shorthands**, **`white-space: break-spaces`**, **Color Level 4 (`oklch`, `oklab`, `lab`, `lch`, space-separated `rgb`/`hsl`)**, **`border-image`** (gradients & 9-slice images), **`@layer` Cascade Layers**, **`@media (prefers-color-scheme)` + `light-dark()`**, **`@container` queries**, **CSS Nesting (`&`)**, **`conic-gradient()`** & **`repeating-linear/radial-gradient()`**, **`@keyframes` animations**, **`@supports`**, animated **`transition`**, **Logical Properties** (`margin-inline`, `padding-block`, `inset`, `inline-size`), **`color-mix(in srgb, ...)`**, **`:is()`/`:where()`**, **`::first-letter` drop-caps**, **`word-spacing`**, **live CSS `cursor` hit-testing** (Arrow/Hand/I-Beam/Crosshair/Move/Not-Allowed/Watch), **`text-shadow`**, **`text-overflow: ellipsis`**, **`outline`/`outline-offset`**, **`accent-color`** (checkboxes, radios, range sliders & progress bars), **`mask-image` gradient fading**, **`<ol start reversed>` / Roman & Alpha / custom markers**, **`writing-mode: vertical`**, **`column-count` multi-column**, **`text-underline-offset` / `text-decoration-thickness`**, Custom Properties (`var()`), `grid-template-areas`, `backdrop-filter: blur()`, expanded **`mix-blend-mode`** (11 modes) & **`filter`** (`sepia`, `hue-rotate`, `saturate`, `contrast`, `invert`, `brightness`, `grayscale`, `blur`, `drop-shadow`), **`clip-path: path(...)` / `polygon()`**, **`object-position`**, `font-variant: small-caps`, `min()`/`max()`/`clamp()`, `aspect-ratio`, `position: fixed`/`sticky`, `box-shadow: inset`, interactive text & input highlighting, Find-in-Page (`Ctrl+F`/`Cmd+F`), **`#fragment` anchor jump & `scrollIntoView()`**, **Reader Mode (`Cmd+Shift+R`)**, **Text-Only / Toggle Images (`Cmd+Shift+I`)**, **`View Page Source (Cmd+U)` & `Page Info (Cmd+I)`**, **`about:storage` Cookies & Storage Inspector**, Chrome-style **DevTools (`F12` / `about:console`)**, RFC 6265 cookies, and live `QuickJS-ng` DOM scripting (**Pure-C++ RFC 3394 `AES-KW` `wrapKey()`/`unwrapKey()`**, **`EventTarget.addEventListener` `{ once, passive, signal }`**, **`HTMLElement.prototype.inert` / `[inert]`**, **reactive WHATWG `URL.prototype` setters**, **Web Crypto `generateKey()` + `exportKey()`/`importKey()` JWK/raw**, **full `DOMException` code table**, **`AbortSignal.abort(reason)`**, **`HTMLDialogElement.requestClose()`**, **`Intl.DisplayNames` & `Intl.Locale`**, **`document.elementFromPoint()` / `elementsFromPoint()`**, **Constructable Stylesheets `new CSSStyleSheet()`/`replaceSync()`/`adoptedStyleSheets`**, **`TextEncoderStream`/`TextDecoderStream`**, **`Event.prototype.composedPath()`**, **`<details>`/`popover` `toggle`/`beforetoggle` events**, **ES2023/2024 `String.isWellFormed`/`toWellFormed` & `Array.findLast`/`findLastIndex`**, **HTML Sanitizer API `Element.prototype.setHTML()` & `Document.parseHTML()`**, **Fetch/File `Response`/`Request`/`Blob.prototype.bytes()`**, **`Intl.DurationFormat`**, **`navigator.locks` Web Locks API**, **ES2024 `ArrayBuffer.prototype.transfer()`**, **ES2025 `DataView.getFloat16`/`setFloat16`**, **WHATWG `URLSearchParams` `size` + 2-arg `has`/`delete`**, **TC39 `Temporal` Core (`PlainDate`/`PlainTime`/`PlainDateTime`/`Duration`/`Instant`/`Now`)**, **async `cookieStore` synced with RFC 6265 jar**, **ES2025 `Float16Array` & `Math.f16round()`**, **`history.pushState`/`replaceState`/`popstate`**, **`document.createElementNS` & SVG `getBBox()`**, **ES2025 `Iterator` Helpers (`Iterator.from`/`.map`/`.filter`/`.take`/`.drop`/`.flatMap`/`.reduce`/`.toArray`)**, **RFC 4122 v4 `crypto.randomUUID()`**, **`scheduler.yield()` / `postTask()` & `reportError()`**, **clean-room Web Audio API `AudioContext`/`OscillatorNode`/`GainNode`/`AnalyserNode` Cooley-Tukey FFT/`AudioBuffer`**, **`PerformanceObserver`**, **ES2025 `RegExp.escape()` & `Error.isError()`**, **`Intl.Collator` / `PluralRules` / `Segmenter`**, **`TextEncoder.encodeInto()`**, **TC39 `Uint8Array` Base64/Hex**, **ES2025 `Set` algebra (`union`/`intersection`/`difference`/`symmetricDifference`/`isSubsetOf`/`isSupersetOf`/`isDisjointFrom`)**, **`CSS.supports()` / `CSS.escape()`**, **`DOMMatrix` / `DOMPoint` / `DOMRect`**, **ES2024 `Promise.withResolvers()` / `Object.groupBy()` / `Map.groupBy()`**, **complete `getComputedStyle()` + `Element.closest()`/`matches()`**, **pure-C++ `CompressionStream`/`DecompressionStream` (`gzip`, `deflate`, `deflate-raw`)**, **`IndexedDB`** with stores/indexes/cursors/transactions, **complete pure-C++ `crypto.subtle` AES-GCM + AES-CBC + AES-CTR + HKDF + SHA-1/256/384/512 + HMAC + PBKDF2**, **in-process `Blob` `Worker`**, **`EventTarget` subclassing**, **full `structuredClone` (circular/TypedArray/DataView/Map/Set)**, **DOM `Range` & `Selection`**, **`HTMLTableElement`** `insertRow`/`insertCell`/`deleteRow`, **Web Streams `ReadableStream`/`WritableStream`/`TransformStream` + `Response.body`**, **`EventSource` (SSE)**, `customElements`, User Timing `performance.mark`/`measure`, `AbortSignal.timeout`/`any`/`throwIfAborted`, `URLPattern`, `URL.canParse`/`URL.parse`, `FormData`, `document.styleSheets` CSSOM `insertRule`/`deleteRule`, `queueMicrotask`, `navigator.clipboard`, `XMLHttpRequest`, `Headers`/`Request`/`Response`, `sessionStorage`, `BroadcastChannel`, `Intl.NumberFormat`/`DateTimeFormat`/`RelativeTimeFormat`/`ListFormat`, `Blob`, `File`, `FileReader`, `URL.createObjectURL`, `URL`, `DOMParser`, `CustomEvent`, `fetch`, `localStorage`, `requestAnimationFrame`, `MutationObserver` (`attributeOldValue`), `ResizeObserver` (`borderBoxSize`/`contentRect`), `IntersectionObserver`).
  - Available **Tabbed OS-Embedded (`MacWeb 7.5`, `Cmd+T`/`W`, `Cmd+1..8` Direct Tab Switch, `Cmd+Shift+D` Duplicate Tab, `Cmd+Shift+T` Reopen Closed Tab, Live CSS Cursors, `Dark` Mode, `Img` Text-Only toggle, Reader Mode, View Source, Page Info, `about:storage`, `Export Bookmarks HTML`, History & `[bookmarks]` INI)**, as a **Native 68000 App (`MacWeb (68k)`, with Live CSS Cursors `0xAE10` & Reader Mode)**, as a **Native PowerPC App (`MacWeb (PPC)`, with Folder Tabs, Live CSS Cursors, Inline Find `Cmd+F`/`G`, `Bookmarks` Menu `Cmd+D`, `Prefer Dark Mode`, `Load Images`, `Cookies & Storage`, Reader Mode, View Source & Page Info)**, and as a **Self-Contained Standalone Browser (`browser/src/`)** cross-compiled for **Linux x64**, **Windows x64** (with embedded Classic MacWeb `.ico`), **Motorola m68k**, **PowerPC 32-bit BE**, and **real Classic Mac OS (`MACWEB_REAL_MACOS=1`, with **`Bookmarks → Add Bookmark... (Cmd+D)` native modal dialog**, **`Edit → Find... (Cmd+F)` native modal dialog**, `File → Print Page... (Cmd+P)`, `File → Open Location... (Cmd+O)` native modal dialog, Tabbed Browsing `Cmd+T`/`W`, `Cmd+1..8` & `Cmd+]`/`[` Tab Cycling, `Window` Menu Open Tabs List, `View → Show Status Bar` Toggle, Live `[title]` Tooltip & Link Status Bar, `Go → Home (Cmd+Shift+H)`, `Edit → Copy Page URL (Cmd+Shift+C)`, `Edit → Select All (Cmd+A)` & `Copy (Cmd+C)` page text, `Cmd+L` Select-All Address Bar, `File → Duplicate Tab (Cmd+D)`, `File → Reopen Closed Tab (Cmd+Shift+T)`, Live Classic Mac CSS Cursors, `#fragment` anchor jumping, URL Normalization, `Go → Cookies & Storage...`, `View → Load Images (Cmd+Shift+I)`, `File → Export Bookmarks HTML...`, `View → Reload Fresh (Cmd+E)`, `Window → Zoom Window`, `History` menu + `Clear History`, `View → Reader Mode (Cmd+Shift+R)`, `View → Prefer Dark Mode`, `View Page Source (Cmd+U)` & `Page Info (Cmd+I)`, PageUp/Down/Spacebar/Cmd+G/Cmd+Shift+G nav, `Preferences` persistence, Zoom `Cmd+`/`-`/`0` with live `%` status flash, live Bookmarks, UA Switcher, and `File → Save Page As HTML...`)**.
- **Authentic Mac OS 7.5.5 Desktop, Extensions Manager, Modular Control Strip & PowerPC Flagship Apps**:
  - **Clean-Room Real Classic Mac Packaging (`tools/macpkg/` & `cmake/multiversal_stubs/`)**: Run `make mac-packages` (or `./build-linux/macpkg --build-suite <dir>`) to emit ready-to-drop **MacBinary II (`.bin`)** bundles (exact CRC-16-CCITT) and genuine **1.44 MB HFS `.dsk`** disk images (dual data/resource forks, Catalog & Extents B-Trees, `'Joy!peff'` PowerPC PEF + `'cfrg'`/`'BNDL'`/`'ICN#'` resources) mountable on real vintage Macs, Mini vMac, Basilisk II, SheepShaver, and ClassicMac itself — plus 16 clean-room MIT Multiversal stub headers verifying all 8 `*_REAL_MACOS=1` entrypoints compile warning-free!
- **Modular Codebase & 7 Standalone Apps (`apps/`, `browser/src/`, `wallpapers/`)**: All browser source code lives self-contained in `browser/src/` split across 4 focused TUs (`web_engine.cpp`, `web_svg_math.cpp`, `web_crypto.cpp`, `web_css_preprocess.cpp` + `browser/resources/macweb.r`), `src/mac_desktop.cpp` is split across 4 focused TUs (`mac_desktop.cpp`, `desktop_wallpapers.cpp`, `desktop_control_panels.cpp`, `desktop_accessories.cpp`), all 17 PowerPC demos live in optional `apps/ppc_demos/` (`-DCLASSICMAC_WITH_PPC_DEMOS=ON|OFF`) alongside `apps/ppc_sdk/` (`hello_ppc.cpp` & `qd_demo_ppc.cpp`), and **7 standalone cross-platform apps** — **`apps/macpaint/`**, **`apps/simpletext/`**, **`apps/calculator/`**, **`apps/movieplayer/`**, **`apps/script_editor/`**, **`apps/disk_first_aid/`**, and **`apps/system_profiler/`** — each include Retro68 `.r` Rez resource files (`'SIZE'`, `'vers'`, `'BNDL'`, `'FREF'`, `'ICN#'`, `'MBAR'`) and build independently for Linux x64, Windows x64, and real Classic Mac OS (PPC/68k)!
  - **Classic Macintosh Executable & Window Icons**: Clean-room multi-resolution `.ico` (`16×16`–`256×256`) embedded in `classicmac.exe`, `macweb.exe`, and all 7 standalone Windows `.exe` apps via Win32 `.rc`/`windres`, plus live `SDL_SetWindowIcon()` on Linux & Windows.
  - **Classic Macintosh `wallpapers/` Pack & `Desktop Patterns & Pictures`**: Includes **6 high-resolution clean-room Classic Macintosh wallpapers** in `wallpapers/` (`Classic Blue Swirl`, `Platinum Circuit`, `Happy Mac Pattern`, `California Sunset`, `Zen Pebbles`, `Retro 6-Color Stripes`, auto-discovered & copied next to binaries on build!) plus **8 zero-file procedural wallpapers** (`Retro Stripes`, `Platinum Grid`, `Sierra Sunset`, `Tahoe Ripples`, `Deep Space`, `Happy Mosaic`, `Bondi Wave`, `Vintage Linen`) and custom `.png`/`.jpg`/`.bmp` picker with scrollable list, `Fill`/`Fit`/`Center`/`Tile` modes & 1-bit monochrome fallback. Also includes right-click empty desktop context menu, `General` Folder Protection, **`Keyboard` CP** (6 layouts synced with `Key Caps`), draggable desktop icons with `Always snap to grid`, `Cmd+W`/`Esc`/`Cmd+Q` keyboard UX polish, and expanded `Balloon Help`.
  - **Resolution-Aware Centered Windows & Unlocked Host Resizing**: Apps and Finder windows open centered for the active resolution (accounting for menu bar & Control Strip), host window resizing is unlocked by default (freely adapting the Mac OS desktop dimensions and only constraining aspect ratio when a fixed-resolution guest app requires it), and exiting PPC/68k apps cleanly restores desktop colors, standard CLUT, depth, and resolution.
  - **Native PowerPC 3D FPU `Raytracer (PPC)`** (`--run-demo raytrace-ppc`), **`Neon Snake & Maze Nibbles (PPC)`** (`--run-demo snake-ppc`, 32×22 cyber-grid across Open/Box/Cross Maze arenas, beveled emerald-to-cyan snake, ruby apples, golden bonus stars, radial sparkles & look-ahead Auto-Play AI), **`Classic Reversi AI (PPC)`** (`--run-demo reversi-ppc`, emerald baize & mahogany 8×8 board, 3D specular obsidian/ivory discs, legal-move highlights, positional-weight AI, Undo & Human/AI-vs-AI), **`Space Rocks Vector Arcade (PPC)`** (`--run-demo asteroids-ppc`, glowing vector starship, phosphor persistence trails, splitting jagged asteroids, plasma bolts, radial sparks & Smart Auto-Pilot), **`Falling Blocks Arcade (PPC)`** (`--run-demo blocks-ppc`, 7 beveled 3D tetrominoes, ghost drop outline, Hold/Next boxes, line-clear glow & Smart Auto-Play AI), **`Brick Breaker Arcade (PPC)`** (`--run-demo breakout-ppc`, 6 rainbow rows of 3D beveled bricks, metallic multi-hit & gold bonus bricks, phosphor ball trail, gravity brick sparks, 3 levels & Auto-Demo AI), **`3D Maze Explorer (PPC)`** (`--run-demo maze3d-ppc`, Wolf3D-style DDA textured 3D raycaster across 3 maps with procedural brick/stone/tech/portal textures, depth fog, live 2D Minimap & Auto-Pilot), **`Particle Physics Lab (PPC)`** (`--run-demo particles-ppc`, 512 IEEE-754 FPU particles with phosphor motion trails across Twin-Arm Spiral Galaxy, Gravity Fountain, Interactive Attractor & Aerial Fireworks), **`Demoscene Plasma & Fire Lab (PPC)`** (`--run-demo plasma-ppc`, 4 real-time PPC effects: Multi-Sine Plasma, Roaring Cellular Fire, Polar Vortex Tunnel & Glowing Metaballs with 4 palettes & interactive sparks), **`3D Solid Renderer (PPC)`** (`--run-demo cube3d-ppc`, perspective projection + backface-culled Painter's Algorithm Lambertian flat-shaded & wireframe Cube/Octahedron/Icosahedron/Torus with mouse trackball), **`Conway's Life Lab (PPC)`** (`--run-demo life-ppc`, 96×64 toroidal B3/S23 cellular automata with 256-entry age heatmap, 5 presets, click-to-paint & live MIPS HUD), **`Synth & Oscilloscope (PPC)`** (`--run-demo synth-ppc`, live FPU waveforms, 8-key piano, CRT oscilloscope & 16-band harmonic spectrum), **`Graphing Calculator (PPC)`** (`--run-demo graphcalc-ppc`, ` → Graphing Calculator`), **Interactive `Mandelbrot (PPC)`** (click-to-zoom, Julia Set `J`, live palette cycling `C`), and **Upgraded `QuickDraw (PPC)` Direct-Color & Polygons Showcase** — genuine 32-bit BE PowerPC G3 showcases!
  - **16-bit (`RGB555`) & 32-bit (`xRGB8888`) Direct Color QuickDraw** (`GWorld`, exact 64-bit **even-odd scanline polygons** & `PICT v2` polygon opcodes, **direct-color `OpenCPicture` → `DrawPicture` packType 3/4 replay**, **complex non-rectangular `maskRgn` `CopyBits`**, 16/32-bit `PixPat` fills, fast-path `CopyBits` with 4×4 Bayer ordered dithering, bilinear scaling & full 24-bit RGB arithmetic/transparent transfer modes, `CopyMask`/`CopyDeepMask`, `DirectBitsRect` PICT v2) + PowerPC **`DrawSprocketLib`**, **`OpenTransportLib`**, **Hardened `Drag Manager` (`DragLib`) & Complete System 7.5.5 `FindFolder`**, **Extended `Script Manager`/`Text Utilities`, Color QD `InvertColor`/`RealColor`/`GetSubTable` & `Power Manager` (`BatteryStatus`/`GetBatteryInfo`/`CurrentProcessorSpeed`)**, **Per-Channel `Sound Manager` (`volumeCmd`/`rateCmd`/live guest `callBackCmd` `SndCallBackUPP`/exact `SCStatus`), `Device Manager` Unit Table (`UTableBase`/`GetDCtlEntry`) & `_Pack6` `IUGetIntl`/`IUDatePString`/`IUTimePString`**, **Hardened `Process Manager` (`GetProcessInformation` `0x000018C0`), Lazy `SetResLoad`/`WriteResource`/`GetMaxResourceSize` & `PrValidate`/`PrJobMerge`**, **`FlushEvents` (`stopMask`)/`OSEventAvail`/`GetOSEvent`, `ApplicationZone`/`GetZone`/`SetZone`/`MaxMem`/`StackSpace` & `HiliteColor`**, **64-bit Park-Miller `Random`, `EqualString`/`UpperString`/`FSpSetFLock`/`OpenWD`/`PBHGetVInfoSync`**, **`FontMetrics`/`MeasureText`/`RealFont`/`SetFractEnable`, `Enqueue`/`Dequeue`, Big-Endian `Bit*` Ops & `Component Manager`**, **Non-Rectangular `Region` Set Algebra, `MapPt`/`MapRect`/`MapPoly`/`ScalePt`/`SeedFill`/`CalcMask` & Multi-File Resource Manager (`Count1Types`/`Get1IndType`/`DetachResource`)**, **Offscreen `GWorld` (`UpdateGWorld` `stretchPix`/`clipPix` + `GetPixelsState`/`SetPixelsState`)**, **`TrackControl` Guest PPC `ControlActionUPP`**, **`SoundDispatch` Volume/`SysBeepState` + `StripAddress`/`Translate24To32`**, **`Notification` / `Deferred Task` / Extended `Time Manager` (with guest PPC callbacks)**, **`PBCatSearch` / `PBSetCatInfoSync` / `FSpOpenRF`**, **`List Manager` (with guest PPC `LSearch` callback)**, **`TextEdit` Auto-Scroll (`TEAutoView`/`TEPinScroll`/`TESelView`/`TEFeatureFlag`)**, **`SysEnvirons` & `FindFolder`**, **Menu Manager Extended (`PopUpMenuSelect`/`AddResMenu`/`InsertMenuItem`/`SetItemStyle`/`SetItemIcon`)**, **Memory Handle State (`HGetState`/`HSetState`/`HPurge`/`MoveHHi`/`BlockMoveData`)**, **Dialog Manager Extended (`AppendDITL`/`ShortenDITL`/`StdFilterProc`/guest `ModalFilterProc`)**, **Window Manager (`SetWinColor`/`GetAuxWin`/`SetDeskCPat`/`InvalRgn`/`ValidRgn`)**, **Multi-File Resource Chain (`mapReadOnly`)**, **Date/LongDate & MacRoman Text**, **QuickTime ICM**, **Multi-Flavor Scrap**, **Palette Manager (`AnimatePalette`)**, **Color Picker**, **`TempMem`/`Munger`/`FSpExchangeFiles`**, **`SoundConverter` (IMA4/MACE)**, **Alias Manager**, **FixMath & 64-bit `Wide`**, **Styled TextEdit**, **Pop-Up Menu CDEF**, **Icon Utilities**, **AppleEvents**, **Picture Utilities**, and complete **`MathLib`/`StdCLib`/`SoundLib`**, plus 68k **`OSA / AppleScript Component` (`0xA82A` `'osa '`/`'ascr'`) & `_Pack14` `Help Manager`**, **Hardened `Drag Manager` (`0xABED`) & Complete System 7.5.5 `FindFolder` (`'asup'`/`'cont'`/`'cmnu'`/`'shdf'`/`'strt'`/`'font'`/`'trsh'`)**, **Extended `Script Manager` & `Text Utilities` (`GetScriptManagerVariable`/`CharacterType`/`FindWordBreaks`/`StyledLineBreak`/MacRoman case & diacritics), Color QD `_Color2Index`/`_Index2Color`/`_GetSubTable`/`_MakeITable`/`_CTab2Palette`/`_Palette2CTab`, `_InitPack` & `Power Manager` (`GetBatteryInfo`/`CurrentProcessorSpeed`)**, **Per-Channel `Sound Manager` (`volumeCmd`/`getVolumeCmd`/`rateCmd`/`getRateCmd`/`quietCmd`/`flushCmd`, live guest `callBackCmd` `SndCallBackUPP` & exact `SCStatus`)**, **Real `Device Manager` Unit Table (`UTableBase`/`UnitNtryCnt = 64`, 11 built-in `DCtlEntry` drivers)**, **`_Pack6` `IUGetIntl` (`'itl0'`/`'itl1'`/`'itl2'`/`'itl4'` + date/time formatting)**, **Hardened `Process Manager` (`0xA88F` `0x0037..0x003D`)**, **Lazy `SetResLoad(false)`/`LoadResource`/`GetMaxResourceSize`/`SetResInfo`/`WriteResource`**, **`_GetAppParms` & Hardened `_PrGlue` Print Manager (`PrintDefault`/`PrValidate`/`PrJobMerge`/`PrGeneral`)**, **Color QD Arithmetic & Transparent Transfer Modes (`blend`/`addPin`/`subPin`/`adMax`/`adMin`/`transparent` + `_OpColor`/`_SetCPixel`/`_GetCPixel`)**, **Memory Manager Zone & Heap Introspection (`ApplZone`/`TheZone`/`_SetZone`/`_FreeMem`/`_MaxBlock`/`_StackSpace`)**, **Event Manager (`_FlushEvents` with `stopMask`, `_OSEventAvail`, `_GetOSEvent`, `DoubleTime`/`CaretTime`)**, **Authentic 64-bit Park-Miller QuickDraw `_Random` (`qd.randSeed`)**, **`RelString`/`CmpString`/`UpperString`/`Pack7`/`PtrToHand`/`HandAndHand`**, **Working Directories (`OpenWD`/`GetWDInfo`/`CloseWD`), `FSpSetFLock` (`fLckdErr`) & `PBHGetVInfoSync`**, **`FontMetrics`/`MeasureText`/`RealFont`/`GetFNum`/`GetFontName`/`SetFractEnable`**, **Generic OS Queue (`_Enqueue`/`_Dequeue`) + Big-Endian `Bit*` Ops + `_Delay`**, **`Component Manager` (`0xA82A`) Built-in Multimedia Components**, **True Non-Rectangular `Region` Set Algebra (`UnionRgn`/`SectRgn`/`DiffRgn`/`XorRgn`/`InsetRgn`/`EqualRgn`/`PtInRgn`/`RectInRgn`/`MapRgn`)**, **`MapPt`/`MapRect`/`MapPoly`/`ScalePt`/`SeedFill`/`CalcMask`**, **Complete Multi-File Resource Manager (`Count1Resources`/`Get1IndType`/`Unique1ID`/`HomeResFile`/`DetachResource`)**, **Complete Offscreen `GWorld` (`UpdateGWorld` `stretchPix`/`clipPix` + multi-depth offscreen↔offscreen `CopyBits`)**, **`TrackControl` Live Guest 68k `ControlActionUPP` Callbacks**, **`_SoundDispatch` Volume/`SysBeepState` + `StripAddress`/`Translate24To32`**, **`Notification Manager` (`_NMInstall`/`_NMRemove`) & `Deferred Task Manager` (`_DTInstall` at VBL boundary)**, **Extended `Time Manager` (`_InsXTime`/`_PrimeTime` µs & ms guest callbacks + `_Microseconds`)**, **`PBCatSearch` / `PBSetCatInfoSync` / `FSpOpenRF`**, **`List Manager` (`0xA9E7 _Pack0`, guest `LSearch` comparator/`LDEF`)**, **`TextEdit` Auto-Scroll & Layout (`_TEAutoView`/`_TEPinScroll`/`_TESelView`/`_TECalText`/`TEGetPoint`/`TEGetOffset`)**, **`SysEnvirons` (`0xA090`) & `FindFolder` (`0xA823`)**, **Menu Manager (`_PopUpMenuSelect`, item marks/styles/icons, `_AddResMenu`/`_InsertResMenu`, `_InsMenuItem`/`_DelMenuItem`)**, **Memory Manager Handle State (`HGetState`/`HSetState`/`HPurge`/`MoveHHi`/`BlockMoveData`)**, **Dialog Manager (`AppendDITL`/`ShortenDITL`/`StdFilterProc`/Guest `ModalFilterProc`)**, **Window Manager (`ZoomWindow`/`SetWinColor`/`GetAuxWin`/`InvalRgn`/`ValidRgn`)**, **Multi-File Resource Chain (`mapReadOnly`)**, **Date/LongDate (`0xA9C6`/`0xA9C7`) & MacRoman Case/Diacritics**, **Image Compression Manager (`0xAAA3`)**, **Multi-Flavor Scrap Manager**, **Temporary Memory (`0xA88F`) & `_Munger`**, **`_Pack12` Color Picker (`RGB↔HSV↔HSL↔CMY`)**, **High-Level `FSpExchangeFiles`**, **Color Palette Manager (`AnimateEntry`/`AnimatePalette` live CLUT cycling)**, **Clean-Room Apple `IMA4` (4:1 ADPCM) Decoder & `SoundConverter`**, **Full `Alias Manager` VFS Resolution**, **Styled TextEdit (`_TEDispatch` all 16 selectors)**, **Pop-Up Menu CDEF (`1008..1023`)**, **`CustomGetFile`/`CustomPutFile` guest hooks**, **Complete `FixMath` Fixed/Fract/64-bit `Wide` arithmetic**, **Apple Event Manager**, **Icon Utilities (`0xABC9`)**, **ScriptUtil**, **Vertical Retrace Manager (60 Hz guest VBL callbacks)**, **Speech Synthesis Manager (MacinTalk voices)**, **ShutDown & Power Managers**, **Picture Utilities (`0xA831`)**, **AppleTalk (`.MPP`/`.ATP`/`.XPP`) & Communications Toolbox (`0xA08B`)**, **Text Services Manager**, **MacTCP `.IPP`**, **Slot Manager / `.Display_Video`**, and complete **80-bit SANE** transcendentals/financials.
  - **Extensions Manager** (` → Extensions Manager` & `Macintosh HD → System Folder`) managing 19 authentic Mac OS 7.5.5 System Extensions & Control Strip Modules (`Mac OS 7.5.5 All`, `Base Set`, `All Off`, persisted in `classicmac.ini`), complete with the iconic **Startup Extension Icon Parade** (hold `Shift` at boot for *"Extensions Off"*).
  - **Modular Bottom Control Strip** with authentic upward System 7.5.5 popup menus (`Color Depth`, `Sound Volume`, `Stickies`, `MacWeb`, `Resolution`, `AppleTalk`, `CPU Speed`, `Architecture`, `Extensions`) and collapse/expand tab (with live bidirectional SDL2 volume/mute sync).
  - **5-Tab Control Panels (`General` with Menu Blinking, Caret Blink Rate, Startup Launcher, `File Sharing Monitor`, `QuickTime Settings`, `Startup Disk`, `Users & Groups`, `PC Exchange`, `AppleTalk`, `Modem`, `Text`, `WindowShade`, `Apple Menu`, `Easy Access`, `Patterns`, `Speech`, `Color`, `Numbers`, `TCP/IP`, `Energy Saver`, `Sharing Setup` & `Mouse & Keyboard`, `Monitors & Sound` with 6 Alert Sounds, `Memory` with Live Mountable `RAM Disk`, `Views` with `Labels`, `Always snap to grid` & `Warn before emptying Trash`, `Date & Time`)** + **`File Sharing Monitor` Control Panel** (shared items, live connected users with `Disconnect`/`Reconnect`, animated 16-bar activity graph synced with `Sharing Setup`/`Users & Groups`), **`QuickTime Settings` Control Panel** (`AutoPlay`, Music Synth, Quality & Loop synced with `MoviePlayer` & `AppleCD`, persisted under `[quicktime]`), **Finder Clickable List-View Column Headers & Sort Direction Indicators (`▲`/`▼`)**, **`Startup Disk` Control Panel** (selectable boot volume across `Macintosh HD`, live `RAM Disk`, and mounted volumes + `Play startup chime on Restart`, persisted under `[startupdisk]`), **`Users & Groups` Control Panel** (`<Owner>` live-synced with `Sharing Setup`, `<Guest>`, `New User`/`Remove User`, File Sharing & Program Linking toggles, persisted under `[users]`), **Finder Keyboard Type-Select** (instant prefix icon selection with 0.9s reset timeout), **`PC Exchange` Control Panel** (editable DOS/Windows extension → Mac Creator/Type table with presets, persisted under `[fileexchange]`), **`AppleTalk` Control Panel** (Active/Inactive, Ethernet/Printer/Modem Port, Zone selector `ClassicNet`/`Engineering`/`LocalTalk` live-synced across Control Strip, Chooser & System Profiler, persisted under `[appletalk]`), **Live Mountable `RAM Disk`** (1,024 K clickable desktop volume supporting folders & files via `Control Panels → Memory`), **`Modem` Control Panel** (port/baud/speaker/tone-pulse + phosphor-green AT handshake `Dial Test`, persisted under `[modem]`), **`Text` Control Panel** (`Behavior`, live MacRoman curly `Smart Quotes` in `SimpleText`/`Note Pad`/`Stickies` & `Tab Width`, persisted under `[text]`), **Finder `Edit → Show Clipboard`** live Scrap viewer, **QuickTime 2.5 `MoviePlayer` DA** (interactive controller bar, draggable scrubber, Loop/Quality toggles, 3 procedural animated clips including 3D specular Boing Globe, persisted under `[quicktime]`), **`WindowShade` Control Panel** (enable/disable, 2-click vs 3-click titlebar roll-up, sound toggle, persisted under `[windowshade]`), **`Special → Clean Up Desktop`**, **`Apple Menu Options` Control Panel** (Submenus On/Off & Recent Apps/Docs MRU limits `5..20`, persisted under `[applemenu]`), **`Easy Access` Control Panel** (Sticky Keys with menu-bar latch badge, Slow Keys, Mouse Keys numpad pointer & CloseView 2× Magnifier Lens, persisted under `[accessibility]`), **Classic Mac `Font Suitcase` Viewer** (`System Folder → Fonts`, live TrueType & MacRoman pangram specimens), **`Desktop Patterns` Gallery** (12 clean-room original multi-color 8×8 tileable desktop patterns with live preview & monochrome fallback, persisted under `[desktop]`), **`Speech` Control Panel** (PlainTalk voice selector, 100–260 wpm Speaking Rate slider, Talking Alerts toggle synced with `SimpleText`, persisted under `[speech]`), **`Color` Control Panel** (6 Highlight Color swatches & 5 Window Color tints applied live across text highlights & window accents + WindowShade sound toggle, persisted under `[appearance]`), **Upgraded `About This Macintosh...`** (authentic live stacked memory partition bar graph reflecting open apps & custom `Get Info` allocations), **`Numbers` Control Panel** (Region presets `U.S.`/`U.K.`/`France`/`Germany`/`Japan`, MacRoman currency symbols, live-synced into `Calculator` & `Apple System Profiler`, persisted under `[numbers]`), **`Startup Items` Manager** (auto-launch apps on normal boot, skipped on `Shift` / *"Extensions Off"*, persisted under `[startup]`), **Finder `File → Put Away (Cmd+Y)`** restoring trashed items to original locations, **`TCP/IP` Control Panel** (Open Transport Ethernet/PPP, DHCP/Manual IP/Subnet/Router/DNS + live `Test Connection` diagnostics, persisted under `[network]`), **`Labels` Control Panel** (customizable 7 Finder label names & color swatches live-synced to Finder `Label` menu & `Get Info`, persisted under `[labels]`), **`Energy Saver` Control Panel & `Special → Sleep`** (System/Display sleep sliders, `Sleep Now` breathing LED sleep screen, persisted under `[energy]`), **`Sharing Setup`** (Owner Name, masked password, Macintosh Name, File Sharing & Program Linking synced live with `Apple System Profiler` & `Chooser`, persisted under `[sharing]`), **`Apple System Profiler`** (4 live diagnostic tabs + `Copy Report`), **`Page Setup...`, `Print... (Cmd+P)` & `PrintMonitor` background spooler** (with `.ps` PostScript file output!), **Classic Mac Screen Saver** (`Paper Planes`, `Starfield Warp`, `Bouncing Macs`, `Special → Start Screen Saver`, persisted under `[screensaver]`), **`Script Editor`** (clean-room AppleScript runner controlling Finder, Speech, Dialogs & MacWeb), interactive **Menu Bar Clock**, **`Cmd+~` Window Cycling**, **Application Menu `Hide <App>` / `Hide Others` / `Show All`**, **WindowShade click audio**, **`File → Open Recent`** persisted archive/disk menu & drag-drop status toasts, full **Finder `View` menu** (`by Small Icon`, `Icon`, `Name`, `Size`, `Kind`, `Label`, `Date`), **Real Nested User Folders (`Cmd+N`, drag items in & out), Inline Icon Rename (`Return`) & `Empty Trash...` modal**, **Color `MacPaint`** (16-color strip, 1/3/6 px brush sizes, Spray Can, scanline Flood Fill, `Cmd+Z` Undo/Redo), **`SimpleText`** with **Save-to-`Macintosh HD` & Reopen (`Cmd+S`)**, **PlainTalk Speech (`Cmd+J`, Fred/Victoria/Zarvox/Trinoids)**, **B/I/U Styles**, and **Inline Find (`Cmd+F`/`G`)**, **`Calculator`** with **Paper Tape (`Cmd+T`)**, **`Key Caps`** with live **Option-key MacRoman symbols**, **`Map` DA**, **`Macintosh Guide`** (`Show Me` coach-mark ovals), **`SimpleSound`**, **`Disk First Aid`**, **`Launcher`**, **`Jigsaw Puzzle`**, **Desktop `Text Clipping`s**, **`AppleCD Audio Player`**, `Special → Eject (Cmd+E)` & `Erase Disk...`, live dotted gray XOR window drag outlines, grow boxes, marquee rubber-band multi-select (`Shift+Click`), List View subfolder disclosure triangles, **Get Info (`Cmd+I`) with editable Application Memory Requirements (`Suggested`/`Min`/`Pref` KB)**, 7-color Labels, Duplicate (`Cmd+D`), italic Aliases (`Cmd+M`), `View → Clean Up by Name`, Find File (`Cmd+F`), Balloon Help, Application Menu, Recent Apps/Docs submenus, **Chooser**, **Scrapbook**, **Alarm Clock**, 6-color **Stickies**, **Note Pad**, live 8×8 Desktop Pattern Editor, and authentic Shut Down screen.
- **Archive & Disk Loader**: Drag-and-drop or `--open` `.sit` (StuffIt 1–5), `.sea`, `.hqx` (BinHex), `.bin` (MacBinary), `.dsk`/`.img`/`.hfv` (HFS/MFS/DC42), and `.rsrc`, plus `--shared-dir` for persistent host folder volumes.
- **Arbitrary Dynamic Resolution (up to 4K `3840×2160`) & Fullscreen Immersive Mode**:
  - Switch seamlessly via `View → Display Resolution` (`Auto-Fit Window`, `512×342` .. `2560×1440`), the Control Strip `Res` popup, or `--res WxH` / `--auto-res`.
  - **Fullscreen Immersive Mode** (`View → Immersive Mode`, `Ctrl+Shift+F`, `--immersive`, or Control Strip `Res → Enter Immersive Mode`) hides the host menu bar, status bar, and bezel for edge-to-edge Classic Mac immersion — and dynamically injects **` → Exit Immersive Mode`** into the Apple Menu on the desktop and inside every running 68k or PowerPC application.
  - Automatic `640×480×8` Color QuickDraw for color apps, live Color/Monochrome toggle (`Ctrl+M`), and persistent full-speed Turbo vs vintage 16 MHz Classic Speed modes (`classicmac.ini`).
- **Hardware-Accelerated OpenGL Shader Pipeline (`Ctrl+G`)**:
  - 7 stackable GLSL CRT/phosphor shader modifiers + custom `.frag` loading (`shaders/example_night_phosphor.frag`).
- **Multi-Viewport Dual-CPU Debugger, Browser DevTools & Hex Memory Inspector (Dear ImGui Docking)**:
  - **68000 & PowerPC G3/604 Debugger (`Ctrl+D` / `Ctrl+P`)**: Tabbed 68k + PowerPC debugger with editable registers (with amber register-change diff highlights on BOTH 68k & PPC!), interactive `CR0..CR7` bit toggles, FPR `Double/Float/Hex` views, live MIPS & `insns/f` for both CPUs, live disassembly with CFM import annotations, clickable PC breakpoints, **`Run to Cursor` (`[RunTo]`)**, and **`Export Trace...`** on **both 68k and PowerPC**, **`Break on Event`** checkboxes (auto-pauses on the next click/keypress right at the guest's event handler), deduplicated `(xN)` live 68k Trap Log & 128-entry PowerPC **`CFM Calls`** log, `A6`/`A7` (68k) & `r1` (PPC) Call Stacks, zero-overhead 32-bit **Data Watchpoints** and opt-in **Live Execution Hotspot Profiler** on both 68k and PowerPC, Jump-to-Memory buttons, **`View → Performance HUD`**, **`Help → Keyboard Shortcuts (F1)`**, `File → Save Screenshot (Ctrl+Shift+S)`, and `F5`/`F8`/`Shift+F8`/`F10`/`F11` stepping.
  - **Main Memory Inspector (`Ctrl+E`)**: Live hex/ASCII viewer, search, 1-click **Quick-Jump bar** (`LowMem $0000`, `SysHeap`, `AppHeap`, `Framebuffer`, `VRAM`, `68k A7`, `68k A5`, `PPC r1`), and live memory editor across RAM/VRAM/ROM.
  - **Browser DevTools (`F12`)**: Live Console JS REPL, Network inspector, and Elements DOM tree viewer.

---

## Building (Linux x64, Windows x64, Motorola m68k, PowerPC BE)

Dependencies (`SDL2`, `Dear ImGui`, `GoogleTest`, `litehtml`, `QuickJS-ng`) are resolved automatically via CMake `FetchContent` (or locally from `.deps/`).

```bash
make linux             # -> build-linux/classicmac (Linux x64)
make test              # -> builds & runs all 673 GoogleTest unit & emulator tests
make win64             # -> build-win64/classicmac.exe (static MinGW-w64 x64 binary)
make macweb-linux      # -> build-macweb-linux/macweb (Standalone TLS browser)
make macweb-proxy      # -> build-macweb-proxy/macweb (Companion proxy browser)
make macweb-win64      # -> build-macweb-win64/macweb.exe (Windows x64 browser)
make macweb-m68k-linux # -> Motorola 68020 big-endian MacWeb cross-build
make macweb-ppc-linux  # -> PowerPC 32-bit big-endian MacWeb cross-build
make apps              # -> all 7 standalone clean-room apps (classicpaint, classictext, classiccalc, classicplayer, classicscript, classicdiskcheck, classicprofiler)
make baremetal          # -> portable bare-metal ClassicMac OS (BAREMETAL_PLATFORM=pc_x86_64 default)
make baremetal-qemu     # -> boots baremetal pc_x86_64 live in QEMU with preemptive AppSandbox
make baremetal-ppc      # -> native PowerPC G3/G4/G5 Open Firmware OS ELF (zero PPC emulation!)
make baremetal-ppc-qemu # -> boots baremetal ofw_ppc live on QEMU mac99 Power Mac G4
make baremetal-uefi     # -> Intel Mac / MacBook UEFI PE32+ BOOTX64.EFI
make baremetal-uefi-qemu # -> boots baremetal uefi_mac_x86_64 live in QEMU + OVMF GOP
make baremetal-rpi      # -> Raspberry Pi 3B/4B AArch64 kernel8.img
make baremetal-rpi-qemu # -> boots baremetal rpi_aarch64 live in QEMU raspi3b
make mac-packages       # -> generates clean-room MacBinary II (.bin) & 1.44 MB HFS (.dsk) app suite
make check-all          # -> runs the full multi-platform release verification matrix
```

---

## Running

```bash
./build-linux/classicmac
./build-linux/classicmac --open DinoParkTycoon.sit
./build-linux/classicmac --open Wolfenstein3D-102.sit --arch ppc   # or --arch 68k
# or on Windows:
build-win64\classicmac.exe --open Wolfenstein3D-102.sit
```

CLI options:
- `--open <file>` — mount/launch a `.sit`, `.sea`, `.hqx`, `.bin`, `.dsk`/`.img`/`.hfv`, PEF, ELF32 PPC, or `.rsrc` file
- `--single-app` / `--app` — launch a single Classic Mac app standalone without booting Finder or host menus (`Ctrl+Shift+M` toggles host chrome)
- `--arch <auto|ppc|68k>` — architecture preference for Fat/PowerPC binaries (default: `auto`, prefers PowerPC)
- `--turbo` / `--classic-speed` — unlock CPU to full host speed (default) or cap 68k to vintage ~16 MHz
- `--640x480` — force Mac II `640×480` 256-color mode for launched 68k apps
- `--fast-boot` — skip the startup animation
- `--color` / `--mono` — start in Color QuickDraw (default) or 1-bit Monochrome mode
- `--hires` / `--classic-res` — start in `1024×684` High-Resolution mode (default) or classic `512×342`
- `--res <WxH>` / `--auto-res` — set an arbitrary display resolution (up to `3840×2160`) or automatically fit the host window
- `--immersive` — start in Fullscreen Immersive Mode (exit anytime via ` → Exit Immersive Mode` or `Ctrl+Shift+F`)
- `--shared-dir <folder>` — mount a host directory as a persistent Classic Mac volume
- `--config <classicmac.ini>` — load/save emulator settings from a custom INI file
- `--crt` / `--shader <file.frag>` / `--scanlines` / `--no-bezel` / `--scale <1|2|3>` / `--mute`
- `--run-demo <snake-ppc|reversi-ppc|asteroids-ppc|blocks-ppc|breakout-ppc|maze3d-ppc|particles-ppc|plasma-ppc|cube3d-ppc|life-ppc|synth-ppc|raytrace-ppc|graphcalc-ppc|browser-ppc|mandelbrot-ppc|quickdraw-ppc|bounce-ppc|browser|bounce|qd|moire|hello>` — boot directly into a built-in native PowerPC or 68000 app
- `--headless-screenshot <out.ppm> --frames <N>` — render headlessly to a PPM image

---

## AI Assistance

This project was designed and built collaboratively with **AI assistance** (Google Antigravity / Gemini), which helped architect and implement the Motorola 68020 and PowerPC CPU cores, PEF/CFM loader, bi-directional Mixed Mode Manager, clean-room Mac OS 7.5.5 Toolbox, 8-bit Color QuickDraw & PICT v2 decoder, Virtual HFS & host persistence, MACE 3:1/6:1 & streaming audio engine, `litehtml` + `QuickJS-ng` MacWeb browser, OpenGL GLSL shader pipeline, dual-architecture debugger, cross-platform builds, and GoogleTest suite.

## License

Licensed under the [MIT License](LICENSE). Third-party libraries fetched during the build (`SDL2`, `Dear ImGui`, `litehtml`, `QuickJS-ng`, `stb_image`, `stb_truetype`, `GoogleTest`) remain under their respective open-source licenses.
