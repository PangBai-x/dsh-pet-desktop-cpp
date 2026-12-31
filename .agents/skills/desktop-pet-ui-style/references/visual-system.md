# Desktop UI visual system

## Authority

Use these sources in descending order:

1. component behavior and QSS in `cpp/src/ui/SettingsDialog.cpp` and `cpp/src/ui/UiTheme.cpp` (C++ mainline; the legacy PySide6 reference implementation is the local-only `python/pet/modern_settings_dialog.py` / `python/pet/context_menus/icons.py`);
2. semantic vectors in `cpp/src/core/MenuIcons.cpp` (`menuicons::vectorIcon` and its glyph table);
3. accepted renders in `docs/screenshots/settings-redesign/` (`iteration-9-*`, then `iteration-8-*` — legacy PySide6 renders that the C++ UI was built to match);
4. this summary.

When an accepted change intentionally alters a token, update this reference in the same change.

## Composition

```text
settings window
├── 200 px sidebar (m_sidebar)
│   ├── search and search status
│   └── stable capability domains
└── scrollable page shell (buildPageShell)
    ├── page title
    └── section cards (makeCard), 18 px rhythm
        ├── section title
        ├── setting row
        ├── inset separator
        └── setting row
```

Keep the sidebar domains stable — the C++ nav list (`navItems` in `SettingsDialog.cpp`) is 常规、桌宠、互动、菜单、功能、DSH 连接、Agent 联动、TTS、更新. A platform changes availability inside a domain, not the domain list.

## Typography

Use the Qt system general font. The window establishes 13 px body text; component roles override only when hierarchy requires it. `settingsStyleSheet` in `cpp/src/ui/UiTheme.cpp` is authoritative — the role values below are the legacy baseline it was ported from.

| Role | Size | Weight |
| --- | ---: | ---: |
| Page title | 22 px | 600 |
| Section title / disclosure | 13 px | 600 |
| Setting label / sidebar | 13 px | 500 |
| Setting hint | 12 px | 400 |
| Search status | 11 px | regular |

Let labels and hints wrap. Increase row height from `sizeHint`; do not assign fixed text heights or shrink fonts to make copy fit.

## Layout and spacing

C++ values in `SettingsDialog.cpp` (they match the legacy PySide6 tokens):

| Token | Value |
| --- | ---: |
| Minimum settings window | `720 × 500` (initial `800 × 560`) |
| Sidebar width | `200` |
| Sidebar outer margins | `12, 16, 12, 12` |
| Page shell margins | `30, 24, 28, 20` |
| Page section gap | `18` |
| Section title-to-card gap | `7` |
| Setting row margins | `16, 10, 16, 10` |
| Label-to-control gap | `18` |
| Label-to-hint gap | `2` |
| Tab content gap | `12` |

At 720 px, preserve the sidebar and stack complex editors vertically. Toolbars may use a grid. Controls stay reachable without horizontal page scrolling. At standard/wide widths, let cards fill the page rather than forming narrow nested columns.

The page title and scroll content share one maximum-width contract. Center that contract as a unit so the title follows the content edge when a wide window introduces outer whitespace.

## Surfaces and color

In the C++ mainline every surface color is derived from the character theme by `uitheme::paletteForTheme` (`cpp/src/ui/UiTheme.cpp`): 大肥鱼 → blue-white, 小鲸鱼 → orange-white, each with a light and a dark set (the `ThemePalette` surface / border / ink / `dark*` fields). Do not hard-code neutral grays in new UI. Blue is reserved for selection, focus, checked controls, and active semantic icons.

The legacy PySide6 neutral-gray baseline, kept for reference when porting an old component:

| Surface | Light | Dark |
| --- | --- | --- |
| Window/page | `#fcfcfd` | `#202024` |
| Sidebar | `#f7f7f8` | `#26262b` |
| Card | `#ffffff` | `#2a2a30` |
| Card border | `#e2e4e8` | `#3a3a42` |
| Divider | `#eceef1` | `#33333a` |
| Selected sidebar | `#e3e5e8` | `#3a3a46` |
| Hover | `#f4f5f6` | `#303036` |
| Focus/accent | `#0a84ff` | `#0a84ff` |

Cards use a 12 px radius and 1 px border. Fields use a 7 px radius and 32 px total height. Ordinary buttons use a 7 px radius and at least 26 px height. One-level disclosure headers use a 10 px radius and at least 40 px height.

## Components

- Setting rows are built inline in the page builders of `SettingsDialog.cpp` (label, hint, control in one row; `textPart` splits label from hint; `FlowLayout` handles wrapping button groups). Local widgets in the same file: `ToggleSwitch`, `LazyFontCombo`, `HotkeyEdit`.
- `makeCard(sectionTitle, formWidget)` owns the card surface and inset separators; `buildPageShell` / `makePage` own the page; one-level disclosure is the only supported depth.
- `makeTabsPage` with `TabContainerWidget` is for peer tasks inside one capability domain, not for replacing the sidebar. Tabs use a compact segmented surface, retain keyboard focus, and hidden pages must not impose their minimum width on the active page.
- `MenuLayoutEditor` (`cpp/src/ui/MenuLayoutEditor.*`) gives its editor and preview symmetric labeled panels. It stacks them at compact widths and expands both at wide widths; the toolbar holds `移动到` / `显示/隐藏` / `图标…` menus. The tree owns order, visibility, submenus, separators, aliases, and icon overrides; the status column distinguishes enabled, runtime-disabled, hidden, and platform-unavailable items.
- The legacy `QuickLaunchEditor` was removed together with the quick-launch module (D51); do not reintroduce it.

Reuse these components. Decide responsive placement from font-derived size hints and available width, not platform names or one fixed breakpoint. A new control variant must define light/dark, hover, pressed, focus, disabled, and High DPI behavior before adoption.

## Icons

Use `menuicons::vectorIcon(name, stroke)` and the glyph names in `cpp/src/core/MenuIcons.cpp`; stroke color follows `menuicons::strokeColor(dark)`. Sidebar icons are 18 px monochrome outlines with consistent stroke weight. Color follows the owning widget: muted at rest, accent when selected. Avoid emoji, platform stock icons, and one-off raster icons for navigation or common actions.

## State and motion

- User-hidden removes an item from runtime presentation but keeps its draft location.
- Platform-unavailable remains visible and explained in the editor, but is absent from runtime and preview.
- Disabled content keeps readable hierarchy at reduced contrast.
- Keyboard focus uses the shared accent border and must remain visible on buttons, fields, selects, trees, and disclosure headers.
- Use motion only to explain spatial change. Keep it interruptible and preserve final geometry; settings forms do not animate routine row changes.

## Visual acceptance

The C++ mainline has no automated page-capture script (the legacy `scripts/capture_settings_pages.py` exists only in the local `python/` copy). Capture every affected settings domain at the top of its scroll view on a real desktop — the Windows dev machine is the verified host:

- every affected page at 1100 px window width;
- 720 px for layout changes;
- dark mode or the other character theme for color/surface changes;
- expanded disclosures when disclosure behavior changes.

Inspect the images; file existence alone is not acceptance.
