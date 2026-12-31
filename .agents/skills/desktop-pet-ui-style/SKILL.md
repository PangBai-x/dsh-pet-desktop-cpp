---
name: desktop-pet-ui-style
description: Build or materially restyle this repository's Qt Widgets settings, menus, dialogs, overlays, or desktop widgets with the established visual hierarchy, component tokens, responsive behavior, and screenshot acceptance (C++ mainline under cpp/; the local-only legacy PySide6 copy follows the same system). Use qt-ui-review for review-only requests.
---

# Desktop Pet UI Style

Create new UI as an extension of the Shared UX Contract, not as an isolated skin.

Before editing, read [references/visual-system.md](references/visual-system.md). Treat the referenced implementation and latest accepted screenshots as the live source of truth when they differ from prose.

## Build

1. Place the feature in an existing capability domain and reuse the nearest established component (`SettingsDialog::makePage` / `makeCard` / `makeTabsPage`, the row helpers in the page builders, `uitheme` tokens). Add a new visual primitive only when existing primitives cannot express the required interaction.
2. Compose settings as `page shell → section card → setting row → control`. Keep one persistent setting in one owning row (one `Config` field ↔ one row, default marks through `SettingsDefaultMarks`); other surfaces may deep-link or invoke commands, not duplicate preference state.
3. Apply the shared type, spacing, radius, color, icon, state, and responsive tokens from `uitheme::ThemePalette` / `UiTheme.cpp`. Preserve native platform behavior only where it does not change the Shared UX Contract.
4. Expose control name and description, a keyboard path, visible focus, and distinct unavailable/disabled/hidden/checked states. Platform capability decides whether a control exists; it does not create platform-specific information architecture.
5. Develop behavior red → green at a public Qt or domain seam (Qt Test in `cpp/tests/`). Visual-only changes need a stable token/component assertion plus a real desktop screenshot on the Windows dev machine; macOS / Linux results come only from the manual C++ CI build and must be recorded as inferred, not verified.

## Complete

The change is complete when all affected pages have:

- no clipping or unreachable controls at 1100 px and 720 px window widths;
- light and dark state evidence when colors or containers changed;
- wrapped Chinese/English copy using font metrics rather than fixed text heights;
- semantic monochrome icons from `menuicons` (`cpp/src/core/MenuIcons.*`);
- the focused Qt Test cases, `python cpp/scripts/verify_all.py`, and `git diff --check` passing.

Settings-page evidence: the C++ mainline has no page-capture script — capture real desktop screenshots manually (both window widths for layout changes; dark mode / the other character theme for color changes) and reference them from the PR report. Record verified hosts separately from capability-fake or CI coverage.
