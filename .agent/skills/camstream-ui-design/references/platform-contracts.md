# Platform Engineering Contracts & Active Snapshot

Non-negotiable technical rules per CamStream module.

## 1. CamStream Pro (Android - Kotlin + XML Views)

Current baseline snapshot: `v3.2.2` (UI v2.0). Target hardware focus: landscape `16:9` (Galaxy S23 Ultra / S22 Ultra), plus portrait `9:16` drawer handling.

### Mandatory Invariants

- **Never use Jetpack Compose** or heavy external UI libraries; keep native Android XML Views + Drawables + `Theme.Material3.Dark.NoActionBar`.
- **Never rename or remove any `android:id`** in `layout/activity_main.xml` (219 IDs baseline) or dialogs.
- **Never break `assistControlBar` centering** at the bottom or landscape display cutout/notch margins. Ensure `btnAssistSettings` remains reachable/visible when the side drawer is expanded.
- **Preserve pure OLED Blackout:** `blackoutOverlay` (`#FF000000`), `rootContainer` (`#000000`), and `presentation_hdmi_clean.xml` (`#000000`). Do not swap `#000000` for `#0A0B0D` on OLED blackout layers.
- **No `DayNight` light-mode flash:** Lock theme to `Theme.Material3.Dark.NoActionBar` with `CamStream.Switch` (`res/color/selector_switch_*.xml`) and `CamStream.AlertDialog` (`4dp` rounded dark dialog) so Material 3 purple never leaks into `MaterialSwitch`, `SeekBar`, or `RadioButton`.

### Side Drawer Structure & Behavior (`MainActivity.kt`)

- Top `panelFixedHeader`: un-tinted `@drawable/ic_camstream_pro_mark` + operational readout (`1080p • MANUAL + ESTAB.`), Lens row, flat `btnStream` (`#E89611` IDLE / `#E5352B` LIVE with `<ripple>` and `4dp` radius), and Status row.
- Accordion headers (`sectionHeader*`):
  - **Collapsed:** `@drawable/bg_accordion_card` (`#111318`, `1dp #222630`, `3dp`), icon and chevron tinted `#8A919E`.
  - **Expanded:** `@drawable/bg_accordion_header_expanded` (`#161921`, `1dp #2A2F3A`, `3dp`, `3dp` left bar `#E89611`), icon tinted `#E89611`, title and chevron `#F2F4F7`.
  - Keep summary tags compact in `monospace` so titles never truncate with `...` (especially `Vídeo, Codec...`, `Exposição, Foco & Estabi...`, `Cor & Balanço de Bran...`).
- Footer brand plate: placed **inside the `ScrollView` (`controlPanel`)** after the last accordion and above `Guia & Sobre` (never pinned fixed outside scroll), using `@drawable/ic_camstream_pro_mark` + `CAMSTREAM / PRO` + dynamic `LINK · SRT · RTSP // v${BuildConfig.VERSION_NAME}`.

### Dynamic Contrast Rules

- `tvTallyBadge`: PGM -> `#FFFFFF` on `#E5352B`; PVW -> `#0A0B0D` on `#1DB954`; Standby -> `#F2F4F7` on neutral scrim.
- `btnStream`: IDLE -> `#0A0B0D` on `#E89611`; LIVE -> `#FFFFFF` on `#E5352B`.
- `AudioVuMeterView.kt`: 24 crisp segmented rectangles (no blur), `#20242D` / `#1DB954` / `#E89611` / `#E5352B`.

## 2. CamStream Bridge (Desktop - C++17 + Qt 6)

Current baseline snapshot: `v2.3.0` (UI v2.0).

- Sidebar uses pure Optical C-Gate Bridge SVG mark (`ROUTING / SYSTEM` groups), `3px #E89611` active bar.
- Camera cards: `3px` top stripe + solid chip (`PGM` `#E5352B`, `PVW` `#1DB954`, `STBY` neutral); clean 16:9 preview thumbnail (5 fps, zero overlays on top of video); manual `PGM / PVW / STBY` buttons enabled only in Manual Tally mode.
- `SegmentedVuMeter`: 24 sharp LED segments with optimized repainting, `0 dB` quick reset button in Audio & Outputs.
- System tray icon uses dark chassis for contrast on both light and dark taskbars.

## 3. CamStream Link Plugin (OBS Studio 31+ - Qt 6 Dock)

- Scope all QSS strictly to the CamStream dock widget object names so OBS Studio's global theme is never altered.
- Match Control Instrument v2.0 tokens (`#0A0B0D`, `#111318`, `#222630`, `#E89611`, `#E5352B`, `#1DB954`, `2px-4px` radii).
- Keep Blackout OLED toggle and `10x` telephoto lens controls synchronized with Pro capabilities.

## 4. 1920x1080 Broadcast Placeholders (`STANDBY` & `NO SIGNAL`)

- Clean 4 corners: remove `<g stroke="#222630" stroke-width="1.5" fill="none">` corner brackets and the 4 corner `<text>` nodes (`y="72"` / `y="1018"`).
- **Keep `<radialGradient id="studioVignette">` (`#11141B` -> `#0A0B0D` -> `#07080A`)** and `<rect fill="url(#studioVignette)">` intact.
- Keep `#brand-lockup`, divider line, bilingual copy, and `#status-chip` (`#E89611` STANDBY / `#E5352B` NO SIGNAL) centered.
- Export JPEGs at `92-95%` quality and keep runtime animated spinner untouched without overlapping the center block.

## 5. Offline HTML Manuals (`manual_camstream_pro_v2_0.html` & `manual_camstream_bridge.html`)

- **100% offline:** zero external CDNs, zero Google Fonts URLs.
- Use inline Optical C-Gate SVG mark specific to each product (Pro vs Bridge).
- Zero `.spectral` rainbow strips, zero `backdrop-filter: blur`, zero decorative CSS gradients, zero box-shadow glows on tally boxes.
- Preserve all sections, tables, False Color IRE swatches, FAQs, and search/navigation `<script>` logic intact.

## 6. WiX Toolset v5 Installer (`CamStream-Setup-*.msi`)

- Style `WixUIDialog.bmp` and `WixUIBanner.bmp` with `#0A0B0D` / `#0D0F14` / `#222630` / `#E89611` Control Instrument v2.0 styling and the official ecosystem mark.

## 7. Known Open Polish Items (Update As Closed)

- Pro Android: shorten summary tags on `Exposição, Foco & Estabi...` and `Cor & Balanço de Bran...` accordion headers so full section titles display without ellipsis.
- Bridge / OBS Placeholders: confirm `<radialGradient id="studioVignette">` is preserved after removing the 4 corner guides/texts and re-export JPEGs at 95% if flattened.
