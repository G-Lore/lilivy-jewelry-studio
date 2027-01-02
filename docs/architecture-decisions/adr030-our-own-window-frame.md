# ADR030: On Windows the main window draws its own frame; the system keeps the borders and the behaviour

- Status: Accepted
- Date: 2026-12-25

## Context

The main window had the system's title bar over a menu bar over the ribbon:
three strips before the design, the first in the system's colours whatever
the theme (ADR029). Code editors put the menus, the title and the window's
buttons in one bar of their own. On Windows, a window that gives up the
system's frame also gives up what comes with it unless it is given back:
the resizing borders, the shadow and round corners, snapping to the
screen's edges, the snap layouts that open over Maximise, the system menu,
and a maximised window that leaves the taskbar alone.

Three ways to draw into the title bar were on the table:

- **Qt's own**, `Qt::ExpandedClientAreaHint` (Qt 6.9 and later). Qt 6.12
  draws its own buttons over the window's contents, and tells the system
  that the pointer is on Maximise only while it is pressed, so Windows 11's
  snap layouts, which open on hovering, do not open.
- **QWindowKit**, a library for this. vcpkg has no port of it, and it would
  be one more dependency to carry, for one window.
- **Our own code**, answering the few messages by which Windows asks a
  window about its frame.

## Decision

We will draw the main window's frame ourselves on Windows, with a `TitleBar`
that holds the icon, the menus, the title and the buttons, and answer the
system's questions about it in one file, `src/ui/src/window_frame_win.cpp`.

**Only the title bar is taken over.** In answer to `WM_NCCALCSIZE` the
client area takes the place of the system's title bar, and nothing else: the
borders at the sides and below stay the system's. They are not drawn, so the
window looks frameless, but they resize it from outside its contents, and the
window keeps its styles, its shadow, its round corners, its animations and
snapping. Qt measures a frame changed this way by itself. Taking the whole
window as client area was rejected: the resizing borders would lie over the
edges of the docks and the status bar.

**What a point of the frame is, is decided in a pure function**, `hit_area`,
built and tested on every platform. The Win32 file only measures, asks it and
translates the answer. Maximise is told to be the system's button, which is
what opens the snap layouts; so Qt never sees the mouse on it, and the file
hands the system's messages about it to the bar. Minimise and Close are
ordinary Qt buttons.

**The setting `window/frame = system` brings the system's frame back**, with
the plain menu bar, read when the window is made. It is there for a machine
where our frame misbehaves.

**Native casts are allowed in that one file.** Win32 passes pointers as
integers, and a handle is Qt's integer: `reinterpret_cast` is the interface's
own idiom there. The coding standard (§2, rule 1) names the exception, and
the file's tests, which send real messages to a real window. clang-tidy does
not see the code, which it cannot parse on Linux.

**The program's icon** is `src/app/lilivy.ico`, a committed file, since the
resource compiler runs before anything of ours could draw it. It holds what
`application_icon` renders from `docs/brand/`'s SVGs, each size as a PNG. The
test that compares the two (`the_icon_file_is_the_brands`, in the icons
suite) also writes it, when `LILIVY_WRITE_APP_ICON` is set.

Elsewhere than on Windows the system draws the frame, for now.
*Amended 2026-12-26:* on Linux too the main window draws it, below.

## Consequences

- The window's bar follows the theme, and the design gets the height of one
  strip back.
- Nothing may call `QMainWindow::menuBar()` on a window with a `TitleBar`: it
  would replace it with an empty menu bar.
- The Win32 code is checked by the Windows build alone: `/W4 /WX`, its tests
  under AddressSanitizer, and no clang-tidy or cppcheck.
- The top border is inside the bar: its first pixels resize the window, over
  the menus and the buttons too.
- Snap layouts, dragging between screens of different scales and a hidden
  taskbar are checked by hand; the tests see only the messages behind them.
- A Qt upgrade that changes how the Windows plugin measures frames
  (`WM_NCCALCSIZE` in `qwindowscontext.cpp`) must be read against that file.
- KDDockWidgets makes the native window before the bar exists, with the
  system's title bar counted in. Its frame is measured again once the bar is
  there (`measure_again`), or the window would open higher by that title bar
  wherever Qt keeps it (#218).

## Amendment: the frames Windows still draws (2026-12-26)

**The frames the system draws on Windows take the theme's colours.**
`SystemFrames` watches the application's windows and gives each that is shown,
and all of them when the theme changes, the caption, text and border colours of
our own bar through `DwmSetWindowAttribute`, in `window_frame_win.cpp`.
Windows 10 refuses the three attributes, and its frames stay dark or light.
Drawing the dialogs' frames ourselves was rejected: they need nothing from a
frame but its colours. The system's own file dialogs are left as they are. On
Linux a dialog's frame is the desktop's.

- The colours asked of Windows cannot be read back from it. The tests check
  what is asked for each window; that Windows shows it was checked by eye.

## Amendment: Linux (2026-12-26)

**On Linux the main window is frameless** (`Qt::FramelessWindowHint`), with
the same `TitleBar` and the same `hit_area`. No part of a frame can be kept
there as on Windows, so all four edges lie over the window's contents, five
pixels deep. `WindowGrip` sees the mouse on the native window, before the
widgets do, and asks the window manager to move or resize the window
(`QWindow::startSystemMove`, `startSystemResize`), which then does it as with
any other window, snapping included where it has any. A move is asked for once
the bar is dragged, not when it is pressed: the window manager takes the
pointer over from then on, and a double-click has to reach us to maximise the
window.

**A window that cannot be moved is worse than one with two frames.** Qt says
when the window manager takes no such requests. The first time it does, the
window gets the system's frame back as it stands, and the bar keeps only the
menus. Nothing is stored: the next start tries again. A refusal to a finger
does not count: Qt asks only KWin and Openbox to move a window for a touch, so
on other desktops a touch moves nothing and the mouse does. Nor does one to
the mouse while a finger rests on any window of ours: Qt takes the finger for
what moves the window, and refuses both. Asking beforehand
was rejected: Qt has no question for it, and asking X11 ourselves would be a
dependency for a rare case.

**The window manager's own menu does not open from our bar.** Qt can ask for
it only within its Wayland plugin, for frames that plugin draws, and we build
Qt with its X11 plugin alone. A right click on the bar does nothing, and the
icon is part of the bar: it moves the window. Where the desktop has a key for
that menu, the key is the desktop's and is not touched.

Consequences:

- An edge of the window takes the press from what lies under it: the outermost
  five pixels of the docks, the status bar and the buttons of the bar.
- The tests run without a window manager, so they see what is asked for,
  through a seam, and the real refusal. That a window manager does as asked was
  checked with Openbox, by a script, and not on a GNOME desktop.
