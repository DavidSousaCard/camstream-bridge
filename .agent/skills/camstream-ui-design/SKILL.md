---
name: camstream-ui-design
description: Enforces the official CamStream Ecosystem v2.0 (Optical C-Gate / Control Instrument 92/6/2) visual design system and GUI engineering rules across CamStream Pro (Android XML Views + Kotlin), CamStream Bridge (C++17 + Qt 6), CamStream Link (OBS Studio Qt 6 Dock), offline HTML manuals, 1920x1080 placeholders, and WiX v5 installer visuals. Use for any task that creates, edits, audits, or styles UI components, drawables, themes, QSS, layouts, icons, overlays, or graphic assets inside the CamStream repositories.
---

# CamStream UI & Design System (v2.0)

Apply the Optical C-Gate / Control Instrument v2.0 (92/6/2) visual identity consistently across every CamStream user interface and graphic asset. Load `references/design-tokens-v2.md` for exact color tokens, typography, icons, and SVGs, and `references/platform-contracts.md` before modifying Android XML/Kotlin, Qt 6 widgets, OBS Dock, HTML manuals, or video placeholders.

## When to Use

- Designing, modifying, or reviewing any screen, panel, drawer, accordion, dialog, button, switch, slider, HUD badge, or overlay in CamStream Pro (Android).

- Editing QSS stylesheets, camera cards, VU meters, status badges, or layout widgets in CamStream Bridge (Qt 6) or CamStream Link (OBS Dock).

- Adding or editing vector icons, brand marks, 1920x1080 STANDBY/NO SIGNAL placeholders, or WiX v5 installer bitmaps.

- Updating offline HTML manuals or documentation pages inside any repository.

## Core Design Principles (92 / 6 / 2)

1. **92% anodized monochrome surfaces:** Build interfaces on `#0A0B0D`, `#0D0F14`, `#111318`, `#161921`, and recessed `#07080B` with crisp `1px`/`1dp` borders (`#222630` standard, `#2A2F3A` strong).

2. **6% single brand focus (`#E89611` tungsten):** Use amber strictly for active states, focused inputs, selected lenses/protocols, expanded accordion left bars (`3dp`/`3px`), active icons, and primary idle action buttons. Keep collapsed or static icons neutral `#8A919E`.

3. **2% sacred telemetry:** Reserve `#E5352B` for REC, LIVE, PGM, NO SIGNAL, CLIP, and critical hardware faults. Reserve `#1DB954` for PVW, active NDI/Ethernet signal, connected status, locked focus, and nominal VU range. Never use red or green decoratively.

4. **Machined instrument geometry:** Keep corner radii tight (`2px`/`2dp` badges/chips/reticles, `3px`/`3dp` cards/inputs/accordions/tables, `4px`/`4dp` hero cards/floating bars/primary CTAs). Do not use `999dp` pills, decorative gradients, rainbow strips (`.spectral`), neon glows, or heavy `backdrop-filter` blurs.

5. **Tabular stability:** Apply `monospace` to live numbers, telemetry readouts, versions, dB labels, ISO/shutter/WB values, lenses, ports, and timers so text does not jitter horizontally during live operation.

## Standard Engineering Workflow

1. **Identify the target module** (Pro Android, Bridge Qt 6, Link OBS Dock, HTML manual, Placeholder, or WiX installer) and read the matching section in `references/platform-contracts.md`.

2. **Check tokens before coding:** Reference named tokens (`@color/broadcast_*`, `R.color.broadcast_*`, CSS variables, or shared Qt palette constants) instead of scattering raw hex values.

3. **Enforce contrast rules on dynamic states:**
   - Solid `#E89611` (amber) or `#1DB954` (green) fill -> dark text `#0A0B0D`.
   - Solid `#E5352B` (red) fill -> pure white text `#FFFFFF`.
   - Neutral dark surfaces -> `#F2F4F7` primary, `#8A919E` secondary, `#636A76` muted.

4. **Audit icons and marks:** Keep UI icons 100% outline (`20dp`/`20px`, `24x24` viewport, `strokeWidth="1.75"`, `square` cap, `miter` join). Keep brand marks un-tinted and matched to the exact sub-product (Pro = optical ring, Bridge = 2x2 matrix, Link = dual parallel bars, Master = prism diamond).

5. **Verify no legacy regressions:** Before committing, run a grep check across modified files for deprecated hex colors listed in `references/design-tokens-v2.md` and confirm platform constraints still hold.

## Verification Command (Run Before Finishing)

Use ripgrep/grep across changed source and resource directories to catch leftover legacy colors or forbidden effects:

```bash
rg -i "#(FACC15|FF1744|00E676|00C853|22C55E|4ADE80|2ECC71|5EE07D|34D399|E53935|FF453A|FF3B30|FFFF8A80|09090B|090B10|0F121A|12151C|141418|161A21)|spectral|backdrop-filter" app/src/main/ src/
```

Note: ignore hits strictly inside physical False Color IRE swatch definitions or intentional `#FF000000` / `#000000` OLED Blackout layers.

## Gotchas

- **Material 3 defaults leaking on Android:** Always check `values/themes.xml` and `values-night/themes.xml` stay anchored to dark theme with `CamStream.Switch`, `CamStream.AlertDialog`, and `colorControlActivated` mapped to tungsten `#E89611` so purple/white defaults never appear.

- **Over-decorating collapsed menus:** Never leave accordion icons tinted `#E89611` when collapsed; only the expanded/active section carries the `3dp` amber bar and amber icon tint.

- **Wrong brand mark swap:** Do not replace the Pro optical ring mark with the Bridge 2x2 matrix or Master prism mark.

- **Accidental removal of placeholder vignette:** When cleaning 1920x1080 SVG slates, remove only the corner brackets and 4 corner `<text>` nodes while keeping `<radialGradient id="studioVignette">` intact.
