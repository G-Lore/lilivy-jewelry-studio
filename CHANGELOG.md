# Changelog

All notable, user-visible changes to Lilivy Jewelry Studio are documented here.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

Section headings will be named for released versions, numbered with
[Semantic Versioning](https://semver.org/); nothing has been released yet.

Headings within a section, in this order, omitting any that are empty:
`Added`, `Changed`, `Deprecated`, `Removed`, `Fixed`, `Security`.

## [Unreleased]

### Added

- **Lilivy opens a main window.** The `lilivy` program shows an empty central
  area surrounded by three dockable panels, Layers, Properties and Command;
  **View** closes a panel, and reopens a closed one where it was. The panels are placeholders that later releases fill.
- **Four viewports.** The central area shows the model from the Top, Front,
  Right and in Perspective, shaded with the borders of its faces drawn; for
  now the model is a 20 × 20 × 10 mm box. Drag with the middle mouse button
  to orbit the Perspective view, or with Shift held to pan it; in the other
  views the middle button pans. The wheel zooms. Double-click a view to fill
  the area with it, and again to bring the four back. The viewports need a
  GPU with OpenGL 4.5.
