# OpenVoodoo brand guide

This page applies the identity defined in the repository's brand instructions to assets, documentation and UI. Product truth and current feature status take priority over visual presentation.

## Name and copy

- Display name: **OpenVoodoo**. Code, URLs, files and package references use `openvoodoo`.
- Product descriptor: **An open compatibility layer for legacy graphics APIs.**
- Optional supporting line: **Legacy graphics. Open by design.**
- `2kfi` is the maintainer identity. Use “OpenVoodoo by 2kfi” only for attribution, never as the wordmark.

## Mark concept: the compatibility aperture

The symbol is an open square frame with stepped raster segments that converge into a stable image plane. It reads as two graphics generations meeting inside an open aperture. Geometry is deliberately plain: solid strokes, square corners and negative space. No gradients, glow, bevel, shadow or rotation are part of the identity.

The symbol does not depict hardware, a monitor or a chip, and it is not derived from any third-party mark.

## Assets

| File | Use |
| --- | --- |
| `assets/brand/symbol.svg` | General symbol on dark surfaces; repository avatar and compact UI. |
| `assets/brand/logo-horizontal.svg` | Primary lockup for README, pages and wide headers. |
| `assets/brand/logo-stacked.svg` | Square or narrow layouts where a horizontal lockup will not fit. |
| `assets/brand/logo-monochrome-dark.svg` | One-colour lockup for dark backgrounds; light ink. |
| `assets/brand/logo-monochrome-light.svg` | One-colour lockup for light backgrounds; dark ink. |
| `assets/brand/favicon.svg` | Simplified symbol on a square tile for browser and OS icons. |
| `assets/brand/symbol-16.png`, `symbol-24.png`, `symbol-32.png`, `symbol-48.png`, `symbol-64.png`, `symbol-128.png` | Raster symbol derivatives. |
| `assets/brand/favicon-32.png`, `favicon-64.png` | Raster favicon derivatives. |
| `assets/brand/logo-horizontal-256.png`, `logo-horizontal-512.png` | Raster primary lockup derivatives. |
| `assets/brand/logo-stacked-256.png` | Raster stacked lockup derivative. |
| `assets/brand/design-tokens.css`, `assets/brand/design-tokens.json` | Machine-readable colour, type, spacing and radius tokens. |

SVG files are the source of truth. PNG files are pinned exports made with `rsvg-convert`; regenerate them from SVG rather than editing pixels.

The wordmark in the SVG lockups is live text using `Inter, 'Segoe UI', 'Noto Sans', system-ui, sans-serif` and bold weight. No remote font is required; native fallbacks are acceptable. Raster exports pin the rendered result for contexts that need a fixed bitmap.

## Colour

Exact tokens, also available in `assets/brand/design-tokens.css` and `.json`:

| Token | Hex | Role |
| --- | --- | --- |
| `ov-bg` | `#0B1018` | Main dark background |
| `ov-surface` | `#141D2A` | Panels and cards |
| `ov-surface-raised` | `#1B2838` | Elevated controls and selected surfaces |
| `ov-border` | `#2A394B` | Dividers and subtle borders |
| `ov-text` | `#EDF3FA` | Primary text on dark surfaces |
| `ov-text-muted` | `#A6B4C5` | Secondary text on dark surfaces |
| `ov-cyan` | `#59D6F5` | Primary brand accent, links, focus and active states |
| `ov-blue` | `#568CFA` | Secondary technical accent |
| `ov-violet` | `#9885F5` | Optional supporting accent; use sparingly |
| `ov-amber` | `#F2B866` | Caution, legacy/hardware highlights, secondary emphasis |
| `ov-green` | `#78CDAA` | Success state only |
| `ov-red` | `#F07878` | Error/destructive state only |

Light-surface tokens:

| Token | Hex | Role |
| --- | --- | --- |
| `ov-light-bg` | `#F3F6FA` | Light background |
| `ov-light-surface` | `#FFFFFF` | Light panels and cards |
| `ov-light-surface-raised` | `#EAF0F6` | Light elevated surfaces |
| `ov-light-border` | `#D5DEE8` | Light dividers and borders |
| `ov-light-text` | `#172230` | Primary text on light surfaces |
| `ov-light-text-muted` | `#526274` | Secondary text on light surfaces |

Cyan is the recognisable accent and should stay selective. Amber is supporting, violet is rare, and green/red are reserved for their states. Always pass text and interactive-state contrast checks against WCAG 2.2 AA targets; a dark-surface accent is not automatically readable on a light surface. Pair status with text or an icon, never colour alone.

Measured contrast for the shipped lockups: `ov-text` on `ov-bg` is 17.07:1, `ov-cyan` on `ov-bg` is 11.22:1, `ov-blue` on `ov-bg` is 5.93:1, `ov-light-text` on `ov-light-bg` is 14.81:1, and `ov-light-text-muted` on `ov-light-bg` is 5.77:1. `ov-cyan` on `#FFFFFF` is 1.70:1, so it is not used for text or small icons on white.

## Typography

- Interface and headings: Inter with system sans-serif fallbacks.
- Code, API names, versions, paths and metadata: IBM Plex Mono or JetBrains Mono with `ui-monospace` fallbacks.
- Use sentence case for headings and labels; bold for hierarchy rather than all-caps styling.
- Keep paragraph line length comfortable and use monospace only where it carries technical meaning.
- Do not use novelty, stencil, sci-fi or pixel display fonts for the wordmark or UI.

## Usage rules

- Use the horizontal lockup when the width allows it; use stacked for narrow layouts and `favicon.svg` at icon sizes.
- Keep clear space of at least 8 units around a 64-unit symbol (one stepped unit plus margin). Do not crowd the mark with text or borders.
- Minimum practical sizes: 16 px symbol, 96 px stacked lockup, 180 px horizontal lockup. Below these, switch to the simplified symbol.
- Prefer `logo-monochrome-dark.svg` on dark backgrounds and `logo-monochrome-light.svg` on light backgrounds. Use the full-colour lockup only where the cyan and blue accents remain legible.
- Do not stretch, rotate, outline, crop, recompose or recolour individual parts of the mark. Do not add glow, gradients or shadows.
- Do not place the symbol in a generic rounded-square tile except where an OS icon requires a tile. `favicon.svg` uses a plain square tile.
- Keep decorative patterns away from text, tables, controls and code samples.

## Correct and incorrect examples

| Use | Correct | Incorrect |
| --- | --- | --- |
| Repository header | Full horizontal lockup on `ov-bg`, descriptor below it | Wordmark shrunk until the counter of `o` disappears |
| Light documentation page | Monochrome light lockup on `ov-light-surface` | Dark-background lockup with light text on white |
| Dark UI toolbar | Symbol-only mark with clear space | Symbol stretched to fill a wide button |
| Browser icon | `favicon.svg` at 16–64 px | Full wordmark compressed into a favicon |
| Brand copy | “An open compatibility layer for legacy graphics APIs.” | Absolute claims about coverage, fidelity or game support |
| Product name | `OpenVoodoo` in prose, `openvoodoo` in paths | `Open Voodoo`, `Openvoodoo`, `OpenVOODOO` |

## Claim safety

Brand copy must stay inside what the repository currently verifies. Before adding a technical statement to a hero, graphic or caption, check `README.md`, `docs/COVERAGE.md`, `docs/FEATURE_MATRIX.md` and `panel/README.md`.

- Describe the project as a compatibility layer with an API surface; do not present that surface as a complete implementation or as a like-for-like replacement for another project.
- Do not describe OpenVoodoo as an upstream product, official build, fork, endorsed release or vendor-endorsed project.
- Do not make absolute compatibility, coverage, fidelity, game-support or performance claims unless current documentation and tests verify that exact claim.
- When describing feature status, use only `Implemented`, `Approximated`, `Unsupported` and `Hardware-only` with the meanings defined in the repository instructions and feature matrix.
- A software renderer, software ICD, offscreen present path or CPU-side shim is not evidence of hardware, driver or window-system behaviour. Say which checks actually ran.
- Reference API names factually and only where technically relevant. No third-party logo or artwork is part of this identity.
