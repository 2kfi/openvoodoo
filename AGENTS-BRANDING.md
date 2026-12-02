# AGENTS-BRANDING.md — OpenVoodoo Brand & Visual Identity

> Instructions for any AI or human agent designing, implementing, or updating the OpenVoodoo brand. Treat this file as the source of truth for brand work. Product behavior and technical documentation always take priority over visual storytelling.

## 1. Mission

Create a distinctive, coherent identity for **OpenVoodoo** that feels at home in both retro-graphics preservation and modern systems engineering.

The brand should communicate three things immediately:

1. **Legacy graphics:** the project works with graphics APIs and interfaces associated with older PC software and hardware.
2. **Modern engineering:** this is a carefully built, maintainable compatibility project—not a nostalgia toy or a game launcher.
3. **Openness:** the project is independently developed, clean-room, and open source.

The result should look credible on a GitHub repository, in technical documentation, inside a Windows configuration panel, and on a project website.

## 2. Product truth — do not invent capabilities

OpenVoodoo is a small, clean-room compatibility layer with an API surface that includes DirectDraw, Direct3D 7/8/9, D3D 10/11/12 output shims, and a Glide 2.x-shaped interface. The repository describes a C++17 static/shared library, a stable C ABI, a Rust wrapper, a software reference backend, and an optional runtime-loaded Vulkan device-discovery layer. Vulkan rendering is not yet available. It also contains a Windows-first profile editor.

These are **repository-level summaries**, not permission to imply that every API, feature, game, driver, or rendering path is fully implemented or validated. Before putting a technical claim in a logo lockup, website, README hero, screenshot, or promotional graphic, check the current source of truth:

- `README.md`
- `docs/COVERAGE.md`
- `docs/FEATURE_MATRIX.md`
- `panel/README.md`

Never claim universal compatibility, perfect emulation, better performance, complete API coverage, or guaranteed support for a game unless the repository explicitly verifies that exact claim.

Never describe OpenVoodoo as dgVoodoo2, an official dgVoodoo2 project, an endorsed fork, or an equivalent replacement. The project explicitly makes no equivalence claim. Mention reference projects and API names only factually and where technically relevant.

## 3. Brand architecture and naming

### Product name

- Display name: **OpenVoodoo**
- Code, package, and repository references: `openvoodoo`
- Existing C API prefix: `ov_` (preserve the codebase's actual names)
- Maintainer identity: **2kfi**

OpenVoodoo is the product brand. `2kfi` is the creator/maintainer identity, not a second product name and not the visual centre of the OpenVoodoo identity.

Use **“OpenVoodoo by 2kfi”** only where attribution is useful—for example, an About panel, repository profile, or project credits. Do not make `2kfi/OpenVoodoo` the main wordmark. Do not add the maintainer name to every screen or asset.

### Capitalization

- Use `OpenVoodoo` in headings, prose, and visible product UI.
- Use `openvoodoo` in code, URLs, filenames, package references, and technical identifiers.
- Do not alternate casually between `Open Voodoo`, `Openvoodoo`, `OpenVOODOO`, or `OVoodoo`.

## 4. Positioning and personality

### Positioning statement

**OpenVoodoo is an open compatibility layer that helps legacy graphics interfaces remain usable through modern software and systems.**

### Canonical product descriptor

> An open compatibility layer for legacy graphics APIs.

### Recommended brand line

> **Legacy graphics. Open by design.**

The descriptor explains the product. The brand line is optional supporting copy; do not force it into every interface or document.

### Brand attributes

- **Engineered:** precise, deliberate, technically credible.
- **Open:** welcoming, independent, transparent about limitations.
- **Resilient:** focused on keeping older software interfaces accessible.
- **Quietly distinctive:** recognisable without looking loud or gimmicky.
- **Historically aware:** inspired by the PC graphics era, without pretending to be a 1990s product.

### Avoid

- Generic AI/SaaS visual language: floating blobs, glassmorphism everywhere, generic gradient spheres, and meaningless dashboard cards.
- Gamer/RGB styling: saturated rainbow lighting, aggressive esports typography, unnecessary glow, and fake performance readouts.
- Occult or supernatural clichés: dolls, pins, pentagrams, spell books, skulls, haunted-house imagery, or “black magic” jokes. The name is not an instruction to use those motifs.
- Cheap retro clichés: pixel fonts everywhere, CRT distortion over all content, fake scanlines behind body text, or random 8-bit decorations.
- Corporate stock art: handshakes, office people, generic circuit-board backgrounds, and unrelated chip photography.

## 5. Creative direction — “The compatibility aperture”

Build the identity around the idea of an **open frame that connects two graphics generations**.

A good mark should suggest a combination of:

- an open square or aperture;
- a small number of aligned raster/pixel steps;
- a clean transition from fragmented lines to a stable image plane;
- optionally, a subtle `V` shape formed by negative space.

The visual should communicate translation, compatibility, and an open technical system. Keep it geometric and restrained. It must remain recognisable at favicon size and must not depend on tiny decorative details.

The symbol does not need to literally draw a GPU, monitor, chip, or graphics card. Avoid tracing or imitating existing vendor logos, historical hardware logos, or dgVoodoo2's identity.

### Logo system to create

Create a small, consistent family rather than unrelated marks:

1. **Primary horizontal lockup:** symbol + `OpenVoodoo` wordmark.
2. **Stacked lockup:** symbol above wordmark for square or narrow layouts.
3. **Symbol-only mark:** favicon, app icon, compact panel identity, and repository avatar.
4. **Monochrome versions:** one-colour dark and light variants for documentation, print, and constrained backgrounds.

Supply editable vector source (SVG) for every core logo. Export raster assets only as supporting derivatives.

### Logo constraints

- Prefer solid shapes and negative space over detail.
- No mandatory gradient, glow, bevel, extrusion, or drop shadow.
- Do not place the symbol inside a generic rounded-square app tile unless that tile is specifically needed for an OS icon.
- Do not distort, rotate, outline, stretch, or rearrange the mark's parts.
- Maintain clear space around the lockup of at least the height of the symbol's main internal unit.
- At very small sizes, use the simplified symbol-only version; never shrink the full wordmark until it becomes illegible.

## 6. Colour system

Use a **dark-first graphite and midnight-blue foundation**, with a cool signal-cyan accent. The palette should feel like precise graphics tooling—not a neon gaming peripheral.

### Core tokens

| Token | Hex | Role |
|---|---|---|
| `ov-bg` | `#0B1018` | Main dark background |
| `ov-surface` | `#141D2A` | Panels and cards |
| `ov-surface-raised` | `#1B2838` | Elevated controls and selected surfaces |
| `ov-border` | `#2A394B` | Dividers and subtle borders |
| `ov-text` | `#EDF3FA` | Primary text on dark surfaces |
| `ov-text-muted` | `#A6B4C5` | Secondary text on dark surfaces |
| `ov-cyan` | `#59D6F5` | Primary brand accent, links, focus and active states |
| `ov-blue` | `#568CFA` | Secondary technical accent |
| `ov-violet` | `#9885F5` | Optional supporting accent; use sparingly |
| `ov-amber` | `#F2B866` | Caution, legacy/hardware highlights, and secondary emphasis |
| `ov-green` | `#78CDAA` | Success state only |
| `ov-red` | `#F07878` | Error/destructive state only |

### Light surfaces

When a light theme is required, use a cool neutral base rather than pure white everywhere:

- Background: `#F3F6FA`
- Surface: `#FFFFFF`
- Raised surface: `#EAF0F6`
- Border: `#D5DEE8`
- Primary text: `#172230`
- Secondary text: `#526274`

Use the same cyan as a restrained accent, but verify contrast before using it for text or small icons on a light surface. A dark-theme accent is not automatically accessible on a light background.

### Colour rules

- Cyan is the recognisable brand accent. It should not cover every button, border, and icon at once.
- Use amber as a supporting accent, never as a second primary brand colour.
- Violet is optional and should be rare. Do not create a cyan-purple-pink gradient as the default identity.
- Keep status colours semantically consistent: green means success, amber means caution, red means error/destructive.
- Never communicate status using colour alone; pair it with text or an icon.
- Check text and interactive-state contrast against WCAG 2.2 AA targets before shipping. Do not assume the listed palette combinations pass without testing.
- Keep decorative gradients out of dense technical UI. A subtle cyan-to-blue glow may be used in a marketing hero only when it does not reduce legibility.

## 7. Typography

Use a restrained two-family system:

- **Interface and headings:** Inter, with system sans-serif fallbacks.
- **Code, API names, versions, file paths, and technical metadata:** IBM Plex Mono or JetBrains Mono, with `ui-monospace` fallbacks.

If external fonts are not bundled or available, use native system fonts. Do not make the application depend on a remote font download to render correctly.

### Type rules

- Use sentence case for most headings and labels.
- Use bold weight for hierarchy, not all-caps styling.
- Keep paragraph line length comfortable; technical documentation should remain easy to scan.
- Use monospace only where it conveys technical meaning. Do not set all interface text in a terminal font.
- Keep a clear hierarchy between page title, section heading, field label, helper text, and metadata.
- Avoid novelty, stencil, sci-fi, and pixel display fonts for the main wordmark or UI.

## 8. Shape, spacing, and layout language

- Use a consistent 4 px base spacing scale: 4, 8, 12, 16, 24, 32, 40, 48.
- Prefer compact, purposeful layouts over oversized marketing spacing inside the configuration panel.
- Use modest corner radii: approximately 6–8 px for controls and 8–12 px for panels/cards.
- Use fine borders and restrained surface contrast to establish structure.
- Use a clear grid and predictable alignment. Avoid floating controls and arbitrary offsets.
- Reserve larger, more expressive compositions for a landing page or repository hero—not settings screens or technical tables.

## 9. Graphics and imagery

### Approved visual vocabulary

Use original, purposeful graphics inspired by:

- raster grids and pixel alignment;
- layered image planes;
- simple scanline or signal motifs;
- geometric apertures and frames;
- wireframe geometry and restrained 3D perspective;
- abstract depictions of an older graphics interface passing through a modern compatibility layer.

These elements should be subtle and functional. They may appear in a hero illustration, divider, presentation slide, or explanatory diagram.

### Imagery rules

- Prefer original vector artwork, diagrams, and screenshots of the real project.
- If showing a product UI, capture the actual current panel; never fabricate controls or claim a feature exists because it looks good in a mockup.
- Do not use random hardware photographs as filler.
- Do not use copyrighted game screenshots, box art, or vendor marks as the main brand identity. Use only where permission and context make the use appropriate.
- Do not use 3dfx, NVIDIA, AMD, Microsoft, Wine, or dgVoodoo2 logos as OpenVoodoo identity elements.
- Do not imply affiliation with hardware/API vendors or upstream projects.
- Keep decorative patterns low-contrast and away from text, tables, controls, and code samples.

## 10. Application and website direction

The Windows-first profile editor should feel like a **professional graphics compatibility control panel**. It is a technical utility, not a game launcher and not a flashy gaming overlay.

### Interface principles

- Make profile selection, configuration, paths, backend choices, and status easy to understand.
- Use plain labels and concise explanations. Technical terms are welcome when they are accurate; explain uncommon terms near the control.
- Distinguish editable settings, detected values, defaults, warnings, and unsupported features.
- Make the current profile and active configuration obvious without relying on colour alone.
- Use cyan for focus, active navigation, and primary actions—not for every decorative edge.
- Keep destructive actions visually distinct and require appropriate confirmation.
- Use real state and real capability information. Never create decorative toggles, fake charts, mock device status, or controls that do nothing.
- Support keyboard navigation, visible focus, readable scaling, and high-contrast text.
- Preserve each platform's expected interaction patterns where practical. Do not imitate Windows system UI so closely that the application appears to be part of the operating system.

### Website / README direction

A repository landing page or project website should answer, in this order:

1. What OpenVoodoo is.
2. Which graphics interfaces it targets.
3. What is currently implemented versus incomplete or experimental.
4. How to build, test, and use it.
5. Where to find coverage and feature-status details.

Use one strong project mark, one clear product descriptor, and a real project screenshot or a simple original compatibility diagram. Avoid a hero section that makes the visitor scroll past several screens before reaching the technical facts.

## 11. Brand voice and writing rules

### Voice

Write like an experienced engineer explaining a serious open-source project to another developer: clear, direct, measured, and welcoming.

### Prefer

- Concrete statements over hype.
- “Supports,” “implements,” “provides,” and “is tested on” only when the current repository evidence supports those verbs.
- “Compatibility layer” when describing the project at a high level.
- “Implemented,” “partial,” “stubbed,” “experimental,” and “not yet supported” when describing feature status precisely.
- Short headings, active voice, and specific terminology.

### Avoid

- “Revolutionary,” “ultimate,” “perfect,” “seamless,” “zero compromise,” or “works with everything.”
- “100% compatible” unless an independently defined and measured scope proves it.
- “Emulator” as a casual synonym for the whole project unless the technical context is explicitly accurate.
- “Drop-in replacement” unless the exact API, ABI, behavior, and use case have been verified.
- Claims that OpenVoodoo restores or improves a particular game without reproducible evidence.
- Mocking users who still rely on older hardware or software.

### Sample copy

**Good:** “OpenVoodoo is an open compatibility layer for legacy graphics APIs.”

**Good:** “The software backend provides a reference rendering path. Check the feature matrix for the current implementation status.”

**Avoid:** “Run every classic game flawlessly with the most powerful graphics wrapper ever made.”

## 12. Deliverables for a complete brand pass

When asked to create or implement the OpenVoodoo identity, produce a cohesive set of assets. Adapt filenames to the repository's existing conventions rather than creating duplicate asset folders.

Minimum deliverables:

- Primary horizontal SVG logo.
- Stacked SVG logo.
- Symbol-only SVG.
- Dark and light monochrome logo variants.
- Favicon/app-icon source and practical raster exports.
- A small colour and typography reference.
- A README/repository hero graphic or a real product screenshot treatment.
- A concise brand usage page showing correct and incorrect logo use.
- Reusable design tokens for any UI being updated.

Recommended export sizes when relevant: 16, 24, 32, 48, 64, 128, 256, and 512 px. Keep vector originals as the source of truth. Do not generate dozens of near-identical variants.

Suggested location, only if the repository has no established convention:

```text
assets/brand/
  logo-horizontal.svg
  logo-stacked.svg
  symbol.svg
  logo-monochrome-dark.svg
  logo-monochrome-light.svg
  favicon.svg
  BRAND.md
```

## 13. Agent workflow

Before changing files:

1. Inspect the repository structure and existing assets. Reuse or improve existing work instead of creating competing brand systems.
2. Read the product documentation listed in Section 2. Do not infer implementation status from filenames, TODOs, or mockups.
3. Identify every surface that will display the identity: README, docs, panel, app icon, website, release assets, or social preview.
4. Keep brand work separate from compatibility code. Do not alter API behavior, build logic, exported symbols, configuration semantics, or test expectations as part of a branding task.

During design:

1. Explore a small number of clearly different sketches around the compatibility-aperture concept.
2. Select one direction and make the symbol, wordmark, palette, typography, and UI language agree.
3. Test the logo in monochrome, at small sizes, on light and dark backgrounds, and without the wordmark.
4. Preview the identity in the actual panel and repository README—not only in an isolated presentation mockup.
5. Verify contrast, focus visibility, scaling, and legibility.

Before finishing:

1. Check that all visible product names use the correct capitalization.
2. Check every technical claim against current documentation and feature status.
3. Check that no third-party logo or artwork has been copied or implied as an endorsement.
4. Remove decorative elements that do not improve recognition, hierarchy, or comprehension.
5. Run the relevant UI/build checks if application files changed. Report checks that were not run; never claim they passed without running them.
6. Summarise the assets created, files changed, design decisions, and any remaining limitations.

## 14. Final quality bar

The finished identity should feel like a modern, open-source graphics compatibility project with a subtle connection to the classic PC graphics era.

A developer should be able to recognise it without reading a paragraph. A maintainer should be able to extend it without guessing at colours or typography. A user should be able to distinguish the real product capabilities from the brand presentation.

**Keep the identity open, precise, understated, and technically honest.**
