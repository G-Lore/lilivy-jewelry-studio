// SPDX-License-Identifier: GPL-3.0-or-later
// The one file that speaks Win32 (ADR030). Its casts between integers and
// pointers are the interface's own (CODING_STANDARD.md §2, rule 1).
#include "window_frame_native.hpp"

#include <QtGlobal>

#ifdef Q_OS_WIN

#include <QByteArray>
#include <QColor>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QWidget>

#include <cmath>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h, which they need.
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include "lilivy/ui/system_frames.hpp"
#include "lilivy/ui/title_bar.hpp"
#include "lilivy/ui/window_frame.hpp"

namespace lilivy::ui::detail {
namespace {

/// How much of a maximised window's edge is left to a taskbar that hides
/// there, in pixels: over a window that covers all of it, the taskbar would
/// not come back.
constexpr LONG kTaskbarEdge = 2;

/// How deep the system makes a window's resizing border, in pixels, at the
/// scale of the screen the window is on.
int border_of(HWND window) {
    const UINT dpi = GetDpiForWindow(window);
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) +
           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

bool taskbar_hides_at(UINT edge, const RECT& screen) {
    APPBARDATA bar{};
    bar.cbSize = sizeof(bar);
    bar.uEdge = edge;
    bar.rc = screen;
    return SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar) != 0;
}

/// Leaves the edges of the maximised `client` where a taskbar hides to it.
/// `window` is where the window is going to be, which says the screen: the
/// window itself is still where it was, on another one or minimised.
void leave_hidden_taskbar(const RECT& window, RECT& client) {
    MONITORINFO screen{};
    screen.cbSize = sizeof(screen);
    if (GetMonitorInfoW(MonitorFromRect(&window, MONITOR_DEFAULTTONEAREST), &screen) == FALSE) {
        return;
    }
    if (taskbar_hides_at(ABE_TOP, screen.rcMonitor)) {
        client.top += kTaskbarEdge;
    }
    if (taskbar_hides_at(ABE_BOTTOM, screen.rcMonitor)) {
        client.bottom -= kTaskbarEdge;
    }
    if (taskbar_hides_at(ABE_LEFT, screen.rcMonitor)) {
        client.left += kTaskbarEdge;
    }
    if (taskbar_hides_at(ABE_RIGHT, screen.rcMonitor)) {
        client.right -= kTaskbarEdge;
    }
}

/// WM_NCCALCSIZE: the system's frame but for its title bar, whose place the
/// client area takes. The borders at the sides and below stay the system's:
/// they are not drawn, they resize the window from outside what is, and the
/// shadow and the round corners come with them. A maximised window's top
/// border is past the screen's edge, so the client area starts below it.
std::optional<qintptr> measure(const MSG& message) {
    const auto style = GetWindowLongPtrW(message.hwnd, GWL_STYLE);
    // A minimised window keeps the system's frame, whose measures Qt expects,
    // and a full-screen one has none.
    if (message.wParam == FALSE || IsIconic(message.hwnd) != FALSE ||
        (style & WS_CAPTION) != WS_CAPTION) {
        return std::nullopt;
    }
    RECT& client = reinterpret_cast<NCCALCSIZE_PARAMS*>(message.lParam)->rgrc[0];
    const RECT whole = client;
    const LRESULT result =
        DefWindowProcW(message.hwnd, message.message, message.wParam, message.lParam);
    client.top = whole.top;
    if (IsZoomed(message.hwnd) != FALSE) {
        client.top += border_of(message.hwnd);
        leave_hidden_taskbar(whole, client);
    }
    return result;
}

/// `rect`, of a window's contents in Qt's pixels, on the screen in the
/// system's: `scale` of them each, the contents starting at `origin`.
QRect on_screen(const QRect& rect, double scale, const POINT& origin) {
    const auto at = [scale](int value) { return static_cast<int>(std::lround(value * scale)); };
    // By their edges, so that parts that touch still do.
    const QPoint first(at(rect.x()), at(rect.y()));
    const QPoint end(at(rect.x() + rect.width()), at(rect.y() + rect.height()));
    return QRect(first, QSize(end.x() - first.x(), end.y() - first.y()))
        .translated(origin.x, origin.y);
}

/// WM_NCHITTEST's word for `area`. Minimise and Close are Qt's own buttons,
/// which it tells of the mouse; Maximise is the system's, so that Windows 11
/// opens its snap layouts from it.
LRESULT hit_code(FrameArea area) {
    switch (area) {
        case FrameArea::Client:
        case FrameArea::Minimise:
        case FrameArea::Close:
            return HTCLIENT;
        case FrameArea::Caption:
            return HTCAPTION;
        case FrameArea::SystemMenu:
            return HTSYSMENU;
        case FrameArea::Maximise:
            return HTMAXBUTTON;
        case FrameArea::Left:
            return HTLEFT;
        case FrameArea::Right:
            return HTRIGHT;
        case FrameArea::Top:
            return HTTOP;
        case FrameArea::Bottom:
            return HTBOTTOM;
        case FrameArea::TopLeft:
            return HTTOPLEFT;
        case FrameArea::TopRight:
            return HTTOPRIGHT;
        case FrameArea::BottomLeft:
            return HTBOTTOMLEFT;
        case FrameArea::BottomRight:
            return HTBOTTOMRIGHT;
    }
    std::unreachable();
}

/// WM_NCHITTEST: what is under the pointer, in the system's own pixels, in
/// which the borders are whole numbers.
LRESULT hit_test(const MSG& message, const QWidget& window, const TitleBar& bar) {
    RECT whole{};
    POINT origin{};
    if (GetWindowRect(message.hwnd, &whole) == FALSE ||
        ClientToScreen(message.hwnd, &origin) == FALSE) {
        return HTCLIENT;
    }
    const double scale = window.devicePixelRatioF();
    FrameLayout layout = bar.frame_layout();
    for (QRect* part : {&layout.bar, &layout.icon, &layout.menus, &layout.minimise,
                        &layout.maximise, &layout.close}) {
        *part = on_screen(*part, scale, origin);
    }
    layout.window = QRect(QPoint(whole.left, whole.top), QPoint(whole.right - 1, whole.bottom - 1));
    layout.border = IsZoomed(message.hwnd) != FALSE ? 0 : border_of(message.hwnd);
    return hit_code(
        hit_area(layout, QPoint(GET_X_LPARAM(message.lParam), GET_Y_LPARAM(message.lParam))));
}

/// Takes the press on the icon that has just closed the menu, if that is what
/// did, out of `window`'s messages, where the system leaves it: it would open
/// the menu again.
void drop_closing_press(HWND window) {
    MSG press{};
    if (PeekMessageW(&press, window, WM_NCLBUTTONDOWN, WM_NCLBUTTONDOWN, PM_NOREMOVE) != FALSE &&
        press.wParam == HTSYSMENU) {
        PeekMessageW(&press, window, WM_NCLBUTTONDOWN, WM_NCLBUTTONDOWN, PM_REMOVE);
    }
}

/// Opens the system's menu of the window at `at`, on the screen, and does
/// what is chosen. Qt would take the message the system opens it by for a
/// context menu of the widget there.
void open_system_menu(HWND window, const POINT& at) {
    const HMENU menu = GetSystemMenu(window, FALSE);
    if (menu == nullptr) {
        return;
    }
    const bool maximised = IsZoomed(window) != FALSE;
    const auto enable = [menu](UINT item, bool enabled) {
        EnableMenuItem(menu, item,
                       MF_BYCOMMAND | static_cast<UINT>(enabled ? MF_ENABLED : MF_GRAYED));
    };
    enable(SC_RESTORE, maximised);
    enable(SC_MOVE, !maximised);
    enable(SC_SIZE, !maximised);
    enable(SC_MAXIMIZE, !maximised);
    enable(SC_MINIMIZE, true);
    SetMenuDefaultItem(menu, SC_CLOSE, FALSE);
    const BOOL chosen = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x,
                                         at.y, window, nullptr);
    if (chosen != 0) {
        PostMessageW(window, WM_SYSCOMMAND, static_cast<WPARAM>(chosen), 0);
    } else {
        drop_closing_press(window);
    }
}

/// Opens the system's menu where the icon and the keys do: under the bar, at
/// its left.
void open_menu_under_bar(HWND handle, const QWidget& window, const TitleBar& bar) {
    POINT origin{};
    if (ClientToScreen(handle, &origin) != FALSE) {
        const QRect under = on_screen(bar.frame_layout().bar, window.devicePixelRatioF(), origin);
        open_system_menu(handle, {under.left(), under.bottom() + 1});
    }
}

/// Asks for WM_NCMOUSELEAVE once the pointer leaves the frame.
void track_leaving(HWND window) {
    TRACKMOUSEEVENT track{};
    track.cbSize = sizeof(track);
    track.dwFlags = TME_LEAVE | TME_NONCLIENT;
    track.hwndTrack = window;
    TrackMouseEvent(&track);
}

}  // namespace

std::optional<qintptr> frame_message(QWidget& window, TitleBar& bar, const QByteArray& type,
                                     void* message) {
    if (type != "windows_generic_MSG") {
        return std::nullopt;
    }
    const MSG& given = *static_cast<const MSG*>(message);
    // The part of the frame a WM_NC mouse message is about.
    const bool on_maximise = given.wParam == HTMAXBUTTON;
    const bool on_bar = given.wParam == HTCAPTION || given.wParam == HTSYSMENU;
    switch (given.message) {
        case WM_NCCALCSIZE:
            return measure(given);
        case WM_NCHITTEST:
            return hit_test(given, window, bar);
        case WM_NCMOUSEMOVE:
            bar.show_maximise(on_maximise, on_maximise && bar.maximise_pressed());
            if (on_maximise) {
                track_leaving(given.hwnd);
            }
            return std::nullopt;
        case WM_NCMOUSELEAVE:
            bar.show_maximise(false, false);
            return std::nullopt;
        case WM_NCLBUTTONDOWN:
            if (given.wParam == HTSYSMENU) {
                open_menu_under_bar(given.hwnd, window, bar);
                return 0;
            }
            [[fallthrough]];
        case WM_NCLBUTTONDBLCLK:
            // The system would draw a button of its own over ours. A
            // double-click on the icon is its own (but see #241).
            if (!on_maximise) {
                return std::nullopt;
            }
            bar.show_maximise(true, true);
            return 0;
        case WM_NCLBUTTONUP:
            if (!on_maximise) {
                return std::nullopt;
            }
            if (bar.maximise_pressed()) {
                bar.show_maximise(true, false);
                bar.toggle_maximised();
            }
            return 0;
        case WM_NCRBUTTONDOWN:
            // Kept from the system, which would wait for the release itself.
            return on_bar ? std::optional<qintptr>{0} : std::nullopt;
        case WM_NCRBUTTONUP:
            if (!on_bar) {
                return std::nullopt;
            }
            open_system_menu(given.hwnd, {GET_X_LPARAM(given.lParam), GET_Y_LPARAM(given.lParam)});
            return 0;
        case WM_SYSCHAR:
            // Alt+Space: Qt would open the menu over the bar.
            if (given.wParam != VK_SPACE) {
                return std::nullopt;
            }
            open_menu_under_bar(given.hwnd, window, bar);
            return 0;
        default:
            return std::nullopt;
    }
}

void measure_again(const QWidget& window) {
    if (window.internalWinId() == 0) {
        return;
    }
    constexpr UINT kFrameAlone =
        SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
    SetWindowPos(reinterpret_cast<HWND>(window.internalWinId()), nullptr, 0, 0, 0, 0, kFrameAlone);
}

void colour_frame(const QWidget& window, const FrameColours& colours) {
    const auto handle = reinterpret_cast<HWND>(window.winId());
    const auto set = [handle](DWORD attribute, const QColor& colour) {
        const COLORREF value = RGB(colour.red(), colour.green(), colour.blue());
        // Windows 10 knows none of these attributes and refuses them, which
        // leaves the frame as it was.
        DwmSetWindowAttribute(handle, attribute, &value, sizeof(value));
    };
    set(DWMWA_CAPTION_COLOR, colours.caption);
    set(DWMWA_TEXT_COLOR, colours.text);
    set(DWMWA_BORDER_COLOR, colours.border);
}

}  // namespace lilivy::ui::detail

#else

namespace lilivy::ui::detail {

std::optional<qintptr> frame_message(QWidget& /*window*/, TitleBar& /*bar*/,
                                     const QByteArray& /*type*/, void* /*message*/) {
    return std::nullopt;
}

}  // namespace lilivy::ui::detail

#endif
