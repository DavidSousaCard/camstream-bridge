# Design Tokens, Typography, Icons & SVGs (CamStream v2.0)

## 1. Canonical Color Palette (92 / 6 / 2)

| Role | Hex | Android Resource (`colors.xml`) | Usage |
| :--- | :--- | :--- | :--- |
| Canvas matte | `#0A0B0D` | `broadcast_bg_matte` | Main app background, HTML body |
| Rail / Sidebar | `#0D0F14` | `broadcast_rail_dark` | Side drawers, sidebars, table headers |
| Card / Panel | `#111318` | `broadcast_surface_graphite` | Cards, collapsed accordions, dialogs |
| Elevated surface | `#161921` | `broadcast_surface_elevated` | Hover, expanded header, unselected buttons |
| Recessed well | `#07080B` | `broadcast_well_dark` | EditText, search box, code/pre, flow boxes |
| Pure OLED Black | `#000000` | `broadcast_oled_black` (`#FF000000`) | Blackout OLED, HDMI clean root |
| Standard border | `#222630` | `broadcast_border_slate` | 1px/1dp structural hairlines |
| Strong border | `#2A2F3A` | `broadcast_border_strong` | Active cards, buttons, dividers |
| Text primary | `#F2F4F7` | `broadcast_text_primary` | Headings, active labels, icon base stroke |
| Text secondary | `#8A919E` | `broadcast_text_secondary` | Subtitles, collapsed icons, inactive tabs |
| Text muted | `#636A76` | `broadcast_text_muted` | Hints, slashes, footer technical metadata |
| On-accent dark | `#0A0B0D` | `broadcast_on_accent` | Text/icon on `#E89611` or `#1DB954` |
| Tungsten amber | `#E89611` | `broadcast_accent_amber` | Single operational focus color (6%) |
| Tungsten hover | `#F5A623` | `broadcast_accent_amber_hover` | Interactive hover only |
| Tungsten pressed | `#C97E08` | `broadcast_accent_amber_dark` | Pressed state |
| Tungsten dim bg | `#1F1608` | `broadcast_amber_bg` | Warning HUD / active soft fill |
| PGM / Live Red | `#E5352B` | `broadcast_live_red` | REC, LIVE, PGM, NO SIGNAL, CLIP, critical |
| Red dim bg | `#1A0C0C` | `broadcast_live_red_bg` | Critical HUD / alert soft fill |
| PVW / Signal Green | `#1DB954` | `broadcast_signal_green` | PVW, NDI active, connected, AF lock, VU ok |
| Green dim bg | `#0A1910` | `broadcast_signal_green_bg` | OK alert soft fill |

Translucent Android preview scrims (for camera legibility over live video):

- `broadcast_hud_scrim`: `#D90A0B0D`
- `broadcast_rail_scrim`: `#EB0D0F14`
- `broadcast_badge_neutral_scrim`: `#D9111318`
- `broadcast_amber_scrim`: `#D91F1608`
- `broadcast_live_red_scrim`: `#E61A0C0C`

Functional non-chrome optical exceptions:

- `broadcast_assist_peaking_blue`: `#2979FF` (optical focus peaking color swatch, `2dp` radius)
- `broadcast_wb_warm_indicator`: `#FDBA74` (2000K warm endpoint label)
- `broadcast_wb_cool_indicator`: `#93C5FD` (10000K cool endpoint label)
- QR code quiet zone: `#FFFFFF` (`4dp` radius)
- False Color IRE table swatches: `#EF4444`, `#FACC15`, `#EC4899`, `#22C55E`, `#06B6D4`, `#2563EB`, `#7C3AED`

## 2. Typography

- UI Sans (offline): `"IBM Plex Sans", "Segoe UI Variable", system-ui, -apple-system, sans-serif`
- Telemetry Monospace (offline): `"IBM Plex Mono", Consolas, ui-monospace, monospace`
- Android monospace: `android:fontFamily="monospace"` on all live telemetry, numeric values, badges, lenses, timers, and protocol tags.
- Brand wordmark: `CAMSTREAM` (`#F2F4F7`, bold, uppercase, `0.06em` tracking) + ` / ` (`#636A76`) + product suffix (`#E89611`, bold).

## 3. Geometry & Radii Scale

- `2px` / `2dp`: badges, tags, tally chips, focus reticles, peaking swatches, inline code.
- `3px` / `3dp`: cards, accordion headers/bodies, EditText/search inputs, tables, alerts, camera cards, segmented buttons, HUD boxes.
- `4px` / `4dp`: hero cards, primary stream button, floating bars (`assistControlBar`, `lensSelectorBar`), drawer handle, QR card, modal dialogs.
- Active indicator bar: `3px` / `3dp` solid `#E89611` on the left edge (accordion expanded, active sidebar nav item, hero/alert highlight).

## 4. Segmented VU Meter (24 Discrete LEDs, Zero Blur)

- Inactive LED: `#20242D`
- Nominal (`< -12 dBFS`): `#1DB954`
- Headroom (`-12` to `-3 dBFS`): `#E89611`
- Peak (`>= -3 dBFS`): `#E5352B`

## 5. Sidebar Outline Icon Spec

Applies to `ic_lens_outline`, `ic_broadcast_signal`, `ic_connection_outline`, `ic_video_outline`, `ic_tune`, `ic_iris_outline`, `ic_microphone_outline`, `ic_monitor_outline`, `ic_palette_outline`, `ic_info` (and equivalent Qt/SVG UI icons):

- Size: `20dp x 20dp` (`viewportWidth="24"`, `viewportHeight="24"`)
- Padding box: drawable content fits roughly inside `3..21`
- Outline only: `fillColor="#00000000"`, `strokeColor="#F2F4F7"` (tinted in runtime)
- Stroke: `strokeWidth="1.75"`, `strokeLineCap="square"`, `strokeLineJoin="miter"`
- Runtime tint: `#8A919E` collapsed/static, `#E89611` expanded/active, `#0A0B0D` on amber button (IDLE), `#FFFFFF` on red button (LIVE).

## 6. Official Optical C-Gate Marks

Outer C-Gate bracket (`viewBox="0 0 100 100"`): `M10,10 L90,10 L72,28 L28,28 L28,72 L72,72 L90,90 L10,90 Z`

### Pro Mark (`ic_camstream_pro_mark.xml` / Inline SVG)

Optical ring + focal dot in tungsten (camera capture):

```xml
<?xml version="1.0" encoding="utf-8"?>
<vector xmlns:android="http://schemas.android.com/apk/res/android"
    android:width="24dp"
    android:height="24dp"
    android:viewportWidth="100"
    android:viewportHeight="100">
    <path
        android:fillColor="#F2F4F7"
        android:pathData="M10,10 L90,10 L72,28 L28,28 L28,72 L72,72 L90,90 L10,90 Z" />
    <path
        android:fillColor="#00000000"
        android:strokeColor="#F2F4F7"
        android:strokeWidth="4.5"
        android:pathData="M60,36.5 A13.5,13.5 0 1,0 60,63.5 A13.5,13.5 0 1,0 60,36.5 Z" />
    <path
        android:fillColor="#E89611"
        android:pathData="M60,44.5 A5.5,5.5 0 1,0 60,55.5 A5.5,5.5 0 1,0 60,44.5 Z" />
</vector>
```

```xml
<svg width="28" height="28" viewBox="0 0 100 100" fill="none" xmlns="http://www.w3.org/2000/svg">
  <path d="M10,10 L90,10 L72,28 L28,28 L28,72 L72,72 L90,90 L10,90 Z" fill="#F2F4F7"/>
  <circle cx="60" cy="50" r="13.5" stroke="#F2F4F7" stroke-width="4.5"/>
  <circle cx="60" cy="50" r="5.5" fill="#E89611"/>
</svg>
```

### Bridge Mark (Inline SVG)

2x2 routing matrix (4th quadrant at 58% opacity):

```xml
<svg width="28" height="28" viewBox="0 0 100 100" fill="none" xmlns="http://www.w3.org/2000/svg">
  <path d="M10,10 L90,10 L72,28 L28,28 L28,72 L72,72 L90,90 L10,90 Z" fill="#F2F4F7"/>
  <rect x="44" y="34" width="13" height="13" fill="#E89611"/>
  <rect x="61" y="34" width="13" height="13" fill="#F2F4F7"/>
  <rect x="44" y="51" width="13" height="13" fill="#F2F4F7"/>
  <rect x="61" y="51" width="13" height="13" fill="#F2F4F7" fill-opacity="0.58"/>
</svg>
```

### Master & Link Marks

- **Master (`CAMSTREAM`):** C-Gate + 45-degree prism diamond (Prism Node). Use the official `.svg` file from the brand kit; do not fabricate coordinates.
- **Link:** C-Gate + two parallel 45-degree bars. Use the official `.svg` file from the brand kit; do not fabricate coordinates.

## 7. Legacy Hexes Mapping (Grep & Migrate)

| Legacy Hexes | Replace With |
| :--- | :--- |
| `#FF1744`, `#E53935`, `#FF453A`, `#FF3B30`, `#FFFF8A80` | `#E5352B` (`broadcast_live_red`) |
| `#00E676`, `#00C853`, `#22C55E`, `#4ADE80`, `#2ECC71`, `#5EE07D`, `#34D399` | `#1DB954` (`broadcast_signal_green`) |
| `#FACC15`, `#F59E0B`, static `#F5A623` | `#E89611` (`broadcast_accent_amber`) |
| `#09090B` | `#0A0B0D` (`broadcast_on_accent` / `broadcast_bg_matte`) |
| `#050608`, `#090B10`, `#0F121A`, `#12151C`, `#141418`, `#161A21` | `#0A0B0D` / `#0D0F14` / `#111318` / `#161921` |
| `#F2F4F8`, `#F3F5F9`, `#F4F4F5`, `#E4E4E7`, `#D4D4D8` | `#F2F4F7` (`broadcast_text_primary`) |
| `#A1A1AA`, `#A8B2C5`, `#8E96A4`, `#9BA3B4` | `#8A919E` (`broadcast_text_secondary`) |
| `#888888`, `#6B7280` | `#636A76` (`broadcast_text_muted`) |
