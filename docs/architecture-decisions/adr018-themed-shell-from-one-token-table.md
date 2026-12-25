# ADR018: The shell is themed with Fusion, a palette and a style sheet built from one token table; dark only

- Status: Accepted, amended by [ADR029](adr029-five-themes-switched-live.md): five themes, not one
- Date: 2026-12-08

## Context

Until now the application drew with the platform's own style and colours:
light on Windows, whatever the desktop theme said on Linux, around four
viewports with a dark grey stage. A CAD for jewellery is used for hours with
the eye on the model; the chrome should recede, carry the brand
(`docs/brand/README.md`), and look the same on both reference platforms.

Qt offers four ways to colour widgets:

- **A palette** (`QPalette`), which every built-in style reads. The native
  styles (Windows 11, macOS, some Linux themes) ignore parts of it; Fusion
  draws the same on every platform and honours all of it.
- **A style sheet**, CSS-like. It can say what a palette cannot (a tab's
  underline, a checked chip), but once it touches a widget type it must
  style that type's whole family of sub-controls, and a `.qss` file would
  restate every colour outside any table the code can check.
- **A `QProxyStyle`**, the most code, handed to `QApplication::setStyle` as
  an owning raw pointer, outside the safe subset (ADR008).
- **Per-widget colours** set in code, which scatter the colours through the
  widgets.

## Decision

We will theme the shell from one table of colour tokens named by role
(`ui::Token`, `ui/theme.hpp`), and apply it in `ui::apply_theme`, called by
the application and by the ui tests before any widget exists:

1. the Fusion style, chosen by name, so Qt makes and owns it;
2. the dark colour scheme, which also darkens the native window frame where
   the platform can;
3. a palette built from the tokens, which alone themes menus, tables, scroll
   bars, dialogs and KDDockWidgets' title bars, tabs and separators;
4. a style sheet built in code from the same tokens, saying only what a
   palette cannot, with every rule scoped by an object name or a dynamic
   property (`#ribbon_tabs::tab:selected`, `QToolButton[chip="true"]`),
   never a bare type.

The viewports read their colours from the same table. The text is the
platform's UI family at fixed pixel sizes, since the platforms' default
point sizes differ; no font is bundled. The tones the brand README did not
have are added there as "Interface tones", so that file stays the single
source of the palette, and a test checks every text token against WCAG 2's
4.5:1 on the surfaces it is used on, with `core::contrast_ratio`.

We will ship one theme, dark. Rejected: a light theme now (it halves visual
QA, and a viewport-first CAD is used dark), a `.qss` file, a `QProxyStyle`,
and per-widget colours, for the reasons above.

*Amended 2026-12-25 by [ADR029](adr029-five-themes-switched-live.md):* there
are now five themes, one table of values each, switched while the
application runs. The rest of this record stands.

## Consequences

- One table to change: a light theme, if it comes, is a second set of token
  values, a setting, and a row of icon tints (ADR017), with no asset work.
- The shell no longer follows the desktop's light or dark setting.
- A widget that needs a look the palette cannot give asks for it by object
  name or property, and the rule goes into `theme_stylesheet`; a test
  refuses an unscoped rule.
- Fusion replaces the native look on Windows; that is the point, but native
  dialogs (file choosers) keep the platform's look.
