# Brand

Lilivy is a contraction of *lily of the valley*, the flower the mark is
drawn from: a lily-of-the-valley bell cut like a gem, with a girdle line
and crown facets across the bell and a scalloped hem that reads as the
prongs of a setting. It hangs from an arching stem that ends in a leaf.

| File | Use |
| --- | --- |
| [mark-on-light.svg](mark-on-light.svg) | The mark on a light background |
| [mark-on-dark.svg](mark-on-dark.svg) | The mark on a dark background |
| [app-icon.svg](app-icon.svg) | Application icon and favicon, 48 px and up |
| [icon-small.svg](icon-small.svg) | Favicon and toolbar icon at 16 to 32 px: the facets and the leaf are dropped, the girdle line stays |

All four are drawn on a 100 × 100 grid with no text, so they render the same
wherever they are shown. The wordmark is set in
[Space Grotesk](https://fonts.google.com/specimen/Space+Grotesk) SemiBold:
"Lilivy", always with its capital L, which breaks up the run of thin
letters in l-i-l-i, and "JEWELRY STUDIO" beneath it in small tracked
capitals.

## Palette

The greens and creams are the flower's own: leaf greens and petal creams.
They are too light to carry text, so three darker tones were added for type
and for dark surfaces.

| Name | Hex | Role |
| --- | --- | --- |
| Paper | `#FEFCE7` | Page background |
| Petal | `#F2ECD0` | The bell on dark backgrounds, cards |
| Petal shade | `#E1DBB4` | Borders and dividers |
| Leaf light | `#A6B370` | Highlights, the leaf on dark backgrounds |
| Leaf | `#9AAA65` | The brand green: fills, the stem on dark backgrounds |
| Stem | `#7D914D` | Strokes and icons; the leaf on light backgrounds |
| Moss | `#4E5E2E` | Links and buttons; the bell and stem on light backgrounds |
| Ink | `#262D1C` | Body text |
| Night | `#1E2416` | Dark surfaces, the application icon |

Contrast ratios (WCAG 2), for choosing text colors:

| Foreground | Background | Ratio |
| --- | --- | --- |
| Ink | Paper | 13.76:1 |
| Moss | Paper | 6.85:1 |
| Stem | Paper | 3.37:1: large text and icons only |
| Leaf | Paper | 2.44:1: never text |
| Petal | Night | 13.41:1 |
| Leaf | Night | 6.30:1 |

## Interface tones

The application's dark theme (ADR018) uses the palette above and these
further steps on the same hue, named by the role they play
(`ui::Token`, `src/ui/include/lilivy/ui/theme.hpp`). Ratios are WCAG 2,
computed with `core::contrast_ratio`; a test holds every text tone to
4.5:1 on each surface it is used on, and the control outline to 3:1.

| Token | Hex | Brand name | Use | Contrast |
| --- | --- | --- | --- | --- |
| `bg.window` | `#14180F` | | Behind docks, separators, splitter handles | |
| `bg.panel` | `#1E2416` | Night | Dock contents, menus | |
| `bg.raised` | `#262D1C` | Ink | Title bars, tab strips, status bar, headers, buttons | |
| `bg.input` | `#171C11` | | Line edits, table base, command log | |
| `bg.hover` | `#323B25` | | A hovered button or row | |
| `bg.pressed` | `#3D482D` | | A pressed button | |
| `bg.selected` | `#4E5E2E` | Moss | A selected row, selected text, a checked toggle | Petal on it 5.97:1 |
| `border.subtle` | `#39432B` | | Dividers, group separators (decorative) | 1.53:1 on panel |
| `border.control` | `#707E55` | | The outline of inputs and chips | 3.64:1 on panel |
| `text.primary` | `#F2ECD0` | Petal | Text, the ink of icons | 13.41:1 on panel |
| `text.secondary` | `#BDB99C` | | Labels, unchecked toggles, view titles | 8.02:1 on panel |
| `text.tertiary` | `#9A9C80` | | Placeholders, hidden layers, hints | 5.64:1 on panel |
| `text.disabled` | `#6B6F58` | | Disabled text and icons | 3.06:1 on panel |
| `accent` | `#9AAA65` | Leaf | The accent of icons, a selected tab's underline, links | 6.30:1 on panel |
| `accent.strong` | `#A6B370` | Leaf light | The focus ring; accent on hover and when checked | 7.05:1 on panel |
| `accent.dim` | `#7D914D` | Stem | Pressed accent | 4.57:1 on panel |
| `danger` | `#E5786A` | | Errors (reserved: not used yet) | 5.48:1 on panel |
| `warning` | `#D4AF37` | | Warnings, the default layer's gold (reserved: not used yet) | 7.57:1 on panel |
| `view.background` | `#2A2E28` | | The viewports' background | |
| `view.edge` | `#0F0F12` | | The borders of faces | |
| `view.highlight` | `#FFD600` | | Selected objects | 9.78:1 on view |
| `view.picked` | `#FF4500` | | What a running command has picked | 4.02:1 on view |
| `view.snap` | `#FFD000` | | The snap marker and its label | 9.39:1 on view |
| `view.grid.minor` | `#353A32` | | 1 mm grid lines (reserved for the grid to come) | 1.19:1 on view |
| `view.grid.major` | `#4C5348` | | 10 mm grid lines (reserved) | 1.74:1 on view |
| `view.axis.x` | `#A8443F` | | The grid's x axis (reserved) | 2.34:1 on view |
| `view.axis.y` | `#4C8A4C` | | The grid's y axis (reserved) | 3.32:1 on view |

The viewport is greyer than the chrome on purpose: gold, white metal and
gem colours must read true against it, and the stage should not look like
a panel.
