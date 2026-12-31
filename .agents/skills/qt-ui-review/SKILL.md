---
name: qt-ui-review
description: Review Qt Widgets settings, menus, overlays, QSS, and cross-platform desktop UI changes in this repository (C++ mainline under cpp/; the legacy PySide6 copy is local-only). Use for UI review, accessibility review, visual QA, or changes to persistent settings and menu presentation; do not apply Web DOM/ARIA rules literally.
---

# Qt UI Review

Review changed Qt UI files and tests against the Shared UX Contract. The mainline is the C++ / Qt Widgets UI under `cpp/src/ui/` with shared tokens in `cpp/src/ui/UiTheme.*`; the legacy PySide6 UI lives only in the local, gitignored `python/` copy and is not committed. Read the normative sections (准入 / 准入记录 / 准出) and the D-numbered fork entries of `docs/SETTINGS-CHANGE-GATES.md` when persistent settings or settings-page interaction changed; every applicable exit gate needs evidence or an explicit not-applicable reason.

## Where to look (C++ mainline)

- Settings window: `cpp/src/ui/SettingsDialog.*` (page shell `buildPageShell` / `makePage` / `makeTabsPage`, cards `makeCard`, rows in the page builders), search `cpp/src/core/SettingsSearch.*`, default marks `cpp/src/ui/SettingsDefaultMarks.*`, section guide `cpp/src/ui/SettingsSectionGuide.*`, settings process `cpp/src/core/SettingsProcess.*`, persistent keys `cpp/src/core/Config.*`.
- Menus: `cpp/src/core/MenuLayout.*`, `cpp/src/core/MenuAppearance.*`, `cpp/src/core/MenuIcons.*`, editor `cpp/src/ui/MenuLayoutEditor.*`.
- Overlays and widgets: `cpp/src/ui/PetWindow.*`, `SpeechBubble.*`, `QuickChatBubble.*`, `ChatWindow.*`, `NotificationPopup.*`, `SelectionOverlay.*`, `MarkdownView.*`, `TranslatePanel.*`.
- Theme and QSS: `cpp/src/ui/UiTheme.*` (`uitheme::Theme`, `ThemePalette`, `settingsStyleSheet`, `menuStyleSheet`, `chatStyleSheet`).
- Tests: Qt Test cases in `cpp/tests/` (settings / menu / bubble cases live in `test_core.cpp`); run `python cpp/scripts/verify_all.py` from the repo root.

## Review

Report terse, actionable findings as `file:line - issue`; group by file and write `✓ pass` when no finding exists.

Check:

- one semantic setting/action model feeds every platform presentation and preview;
- keyboard path, Tab order, visible focus, accessible names, and focus restoration;
- long Chinese/English text, system font metrics, High DPI, and `compact/standard/wide` degradation;
- user-hidden, unsupported, temporarily unavailable, disabled, checked, hover, pressed, and focus states remain distinct;
- motion is purposeful, interruptible, and reduced when the platform requests reduced motion;
- capability checks create supported controls/actions only; native appearance may differ without changing semantics;
- tests cross the agreed public seam and cover migration/default recovery, relevant capability matrices, and a real-platform result where available.

Screenshot inspection is evidence for layout and visual state, not a replacement for behavioral tests. Distinguish verified platform results (the Windows dev machine) from inferred ones (macOS / Linux only pass through the manual C++ CI build).
