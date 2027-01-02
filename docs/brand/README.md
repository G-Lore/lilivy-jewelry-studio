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

The application uses both icons: `ui::application_icon` renders them, and
`src/app/lilivy.ico`, the icon in `lilivy.exe`, holds the same pictures. After
a change to either, write that file anew and commit it (behind `xvfb-run -a` on
Linux):

```sh
LILIVY_WRITE_APP_ICON=1 build/debug/tests/lilivy_ui_tests --suite icons the_icon_file_is_the_brands
```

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

The application has five colour themes (ADR029), each a table of the same
roles (`ui::Token`, `src/ui/include/lilivy/ui/theme.hpp`; the values are in
`src/ui/src/theme_colours.hpp`). Ratios are WCAG 2, computed with
`core::contrast_ratio`; in every theme, a test holds each text tone to
4.5:1 on each surface it is used on, and the control outline and the views'
outline, highlight, picked, snap and gumball colours to 3:1.

### Green

The theme of a first start. It uses the palette above and these further
steps on the same hue.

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
| `danger` | `#E5786A` | | Errors: the title of a view that cannot draw | 5.48:1 on panel |
| `warning` | `#D4AF37` | | Warnings, the default layer's gold (reserved: not used yet) | 7.57:1 on panel |
| `view.background` | `#2A2E28` | | The viewports' background | |
| `view.edge` | `#0F0F12` | | The borders of faces | |
| `view.outline` | `#E0E0E0` | | Around a curve whose layer's colour is under 2:1 on the view | 10.47:1 on view |
| `view.highlight` | `#FFD600` | | Selected objects | 9.78:1 on view |
| `view.picked` | `#FF4500` | | What a running command has picked | 4.02:1 on view |
| `view.snap` | `#FFD000` | | The snap marker and its label | 9.39:1 on view |
| `view.grid.minor` | `#353A32` | | 1 mm grid lines | 1.19:1 on view |
| `view.grid.major` | `#4C5348` | | 10 mm grid lines | 1.74:1 on view |
| `view.axis.x` | `#A8443F` | | The grid's x axis | 2.34:1 on view |
| `view.axis.y` | `#4C8A4C` | | The grid's y axis | 3.32:1 on view |
| `view.handle.x` | `#E63838` | | The gumball's x handles | 3.28:1 on view |
| `view.handle.y` | `#4DCC4D` | | The gumball's y handles | 6.62:1 on view |
| `view.handle.z` | `#4D80FF` | | The gumball's z handles | 3.85:1 on view |

### Dark, Light, Gray and Blue

In brackets, the contrast: of Petal's counterpart, `text.primary`, on
`bg.selected`; of borders, text, accents, `danger` and `warning` on
`bg.panel`; of the views' colours on `view.background`.

| Token | Dark | Light | Gray | Blue |
| --- | --- | --- | --- | --- |
| `bg.window` | `#141414` | `#E5E5E5` | `#3A3A3A` | `#001126` |
| `bg.panel` | `#1F1F1F` | `#F8F8F8` | `#535353` | `#001C40` |
| `bg.raised` | `#181818` | `#EFEFEF` | `#484848` | `#001733` |
| `bg.input` | `#2A2A2A` | `#FFFFFF` | `#3F3F3F` | `#002451` |
| `bg.hover` | `#2F2F2F` | `#E4E4E4` | `#5E5E5E` | `#0B3A73` |
| `bg.pressed` | `#3C3C3C` | `#D6D6D6` | `#6C6C6C` | `#154A8A` |
| `bg.selected` | `#04395E` (9.08) | `#C5DDF3` (11.92) | `#2F5F8F` (6.11) | `#1F5596` (7.51) |
| `border.subtle` | `#3A3A3A` (1.45) | `#D0D0D0` (1.45) | `#6B6B6B` (1.44) | `#173A66` (1.48) |
| `border.control` | `#808080` (4.17) | `#808080` (3.72) | `#A8A8A8` (3.23) | `#6F93BF` (5.32) |
| `text.primary` | `#E0E0E0` (12.49) | `#1E1E1E` (15.70) | `#F5F5F5` (7.06) | `#FFFFFF` (16.93) |
| `text.secondary` | `#B8B8B8` (8.31) | `#4A4A4A` (8.34) | `#DADADA` (5.50) | `#BBDAFF` (11.76) |
| `text.tertiary` | `#989898` (5.71) | `#666666` (5.41) | `#D0D0D0` (4.99) | `#8FB4DE` (7.86) |
| `text.disabled` | `#6E6E6E` (3.23) | `#929292` (2.93) | `#9E9E9E` (2.87) | `#5C7BA3` (3.88) |
| `accent` | `#4DAAFC` (6.65) | `#005FB8` (5.94) | `#9CCBFF` (4.54) | `#BBDAFF` (11.76) |
| `accent.strong` | `#7CC1FF` (8.58) | `#004A91` (8.28) | `#B8DAFF` (5.32) | `#99FFFF` (14.60) |
| `accent.dim` | `#2B7CC4` (3.75) | `#3B82C4` (3.82) | `#7FB0E6` (3.39) | `#8FB4DE` (7.86) |
| `danger` | `#F48771` (6.71) | `#AD0707` (7.04) | `#FFCAC2` (5.30) | `#FF9DA4` (8.56) |
| `warning` | `#D4AF37` (7.84) | `#7A5C00` (5.89) | `#F2D16B` (5.17) | `#FFEEAD` (14.58) |
| `view.background` | `#2B2D2F` | `#D5D9DD` | `#5C5C5C` | `#1C2A3D` |
| `view.edge` | `#0F0F12` | `#2A2A2E` | `#1A1A1C` | `#0A0F16` |
| `view.outline` | `#E0E0E0` (10.47) | `#2A2A2E` (10.07) | `#F5F5F5` (6.13) | `#E0E0E0` (10.99) |
| `view.highlight` | `#FFD600` (9.79) | `#8A3B00` (5.47) | `#FFE34D` (5.21) | `#FFD600` (10.27) |
| `view.picked` | `#FF6A33` (4.85) | `#B00020` (5.16) | `#FFC2A8` (4.31) | `#FF7F50` (5.80) |
| `view.snap` | `#FFD000` (9.40) | `#7A4A00` (5.27) | `#FFE100` (5.10) | `#FFD000` (9.86) |
| `view.grid.minor` | `#373A3C` (1.21) | `#C2C7CC` (1.20) | `#696969` (1.22) | `#26364C` (1.18) |
| `view.grid.major` | `#4F5356` (1.78) | `#A2A8AE` (1.69) | `#838383` (1.76) | `#3B506C` (1.76) |
| `view.axis.x` | `#B04A45` (2.57) | `#B8443F` (3.76) | `#E89A95` (3.02) | `#C25550` (3.25) |
| `view.axis.y` | `#4F914F` (3.62) | `#3F8A3F` (3.01) | `#92D092` (3.71) | `#55995A` (4.21) |
| `view.handle.x` | `#E63838` (3.28) | `#D93030` (3.35) | `#FF918A` (3.08) | `#E63838` (3.44) |
| `view.handle.y` | `#4DCC4D` (6.62) | `#278427` (3.35) | `#5AD15A` (3.41) | `#4DCC4D` (6.95) |
| `view.handle.z` | `#4D80FF` (3.85) | `#2F6BE0` (3.44) | `#8AB4FF` (3.20) | `#4D80FF` (4.04) |

Dark, Light and Blue start from the colours of the Dark Modern, Light Modern
and Tomorrow Night Blue themes of
[Visual Studio Code](https://github.com/microsoft/vscode) (copyright
Microsoft Corporation, MIT licence), changed where our roles or the contrast
minimums asked for it. Gray is a neutral mid grey of our own choosing.

### The viewports

The viewport is close to a neutral grey in every theme, greyer than a
coloured chrome, on purpose: gold, white metal and gem colours must read
true against it, and the stage should not look like a panel.
