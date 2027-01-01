# CAMSTREAM_DESIGN_SYSTEM_v2.0

Canonical single-file reference for the CamStream Ecosystem v2.0 (Optical C-Gate / Control Instrument 92/6/2). Keep this file in the repository root and update the snapshot/backlog section whenever a release closes.

## Snapshot

- CamStream Pro (Android XML Views + Kotlin): `v3.2.2` (UI v2.0)
- CamStream Bridge (C++17 + Qt 6): `v2.3.0` (UI v2.0)
- CamStream Link (OBS Studio Qt 6 Dock): Control Instrument v2.0 scoped QSS
- Offline HTML manuals: v2.0 styled, zero CDNs, inline Optical C-Gate SVGs
- Pending polish: (1) shorten accordion summary tags on `Exposição, Foco & Estabi...` and `Cor & Balanço de Bran...` in Pro; (2) verify `#studioVignette` radial gradient intact in Bridge/OBS SVG-to-JPEG placeholders (quality 92-95%).

## Palette (92 / 6 / 2)

- Surfaces (92%): `#0A0B0D` (matte), `#0D0F14` (rail/sidebar), `#111318` (card), `#161921` (elevated), `#07080B` (well/input/code).
- Pure OLED Black: `#000000` / `#FF000000` (Blackout OLED and HDMI clean root only).
- Borders (`1px`/`1dp`): `#222630` (standard), `#2A2F3A` (strong).
- Text/Icons: `#F2F4F7` (primary), `#8A919E` (secondary/collapsed icon), `#636A76` (muted), `#0A0B0D` (on amber/green), `#FFFFFF` (on PGM red).
- Focus (6%): `#E89611` (tungsten; hover `#F5A623`, pressed `#C97E08`, dim bg `#1F1608`).
- Sacred Telemetry (2%): `#E5352B` (PGM/REC/LIVE/NO SIGNAL/CLIP/critical), `#1DB954` (PVW/NDI/OK/AF lock/nominal VU).
- Functional exceptions: `#2979FF` peaking blue, `#FDBA74`/`#93C5FD` WB endpoints, False Color IRE swatches, `#FFFFFF` QR quiet zone.

## Typography & Geometry

- Sans: `"IBM Plex Sans", "Segoe UI Variable", system-ui, -apple-system, sans-serif`
- Mono: `"IBM Plex Mono", Consolas, ui-monospace, monospace` (all telemetry, versions, dB, ISO/shutter/WB, lenses, timers, ports)
- Radii: `2px`/`2dp` badges/chips/reticles; `3px`/`3dp` cards/inputs/accordions/tables; `4px`/`4dp` hero/bars/primary CTA/dialogs.
- Active bar: `3px`/`3dp` left solid `#E89611`.
- Outline icons: `20dp`/`20px`, `24x24` viewport, `strokeWidth="1.75"`, `square` cap, `miter` join, `#8A919E` inactive, `#E89611` active.
- VU meter: 24 crisp segments, no blur (`#20242D` off, `#1DB954` < -12 dBFS, `#E89611` -12..-3 dBFS, `#E5352B` >= -3 dBFS).

## Portfolio Marks (Optical C-Gate)

- Outer C-Gate (`viewBox="0 0 100 100"`): `M10,10 L90,10 L72,28 L28,28 L28,72 L72,72 L90,90 L10,90 Z`
- Master: prism diamond at 45 degrees (fetch official SVG).
- Pro: optical ring (`cx=60 cy=50 r=13.5 stroke=4.5`) + tungsten dot (`r=5.5 #E89611`).
- Link: two parallel 45-degree bars (fetch official SVG).
- Bridge: 2x2 matrix (`44,34 #E89611`, `61,34 #F2F4F7`, `44,51 #F2F4F7`, `61,51 #F2F4F7 @ 0.58`).

## Non-Negotiables

- Android: no Compose, keep all `android:id` in `activity_main.xml`, keep `assistControlBar` and landscape cutout margins intact, keep `blackoutOverlay` `#FF000000`, keep `CAMSTREAM / PRO` footer inside `ScrollView`, lock dark theme (`Theme.Material3.Dark.NoActionBar`).
- Bridge/OBS: scoped QSS on OBS Dock, clean 16:9 preview thumbnail, 4-corner-clean `1920x1080` placeholders with `#studioVignette` preserved and runtime spinner.
- HTML manuals: 100% offline, zero `.spectral`, zero blur, zero decorative gradients, inline product-specific SVG mark.
