// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/window_frame.hpp"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QCursor>
#include <QDialog>
#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QImage>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QObject>
#include <QPoint>
#include <QPointingDevice>
#include <QPushButton>
#include <QRect>
#include <QSettings>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QTest>
#include <QTimer>
#include <QTouchEvent>
#include <QWidget>
#include <QWindow>
#include <Qt>
#include <QtGlobal>
#include <QtLogging>

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h, which it needs.
#include <shellapi.h>
#endif

#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/system_frames.hpp"
#include "lilivy/ui/theme.hpp"
#include "lilivy/ui/title_bar.hpp"
#include "lilivy/ui/window_grip.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

// A window at (100, 50), 400 by 300, resized from 8 pixels in, its bar 30 high
// inside the borders at its sides, as Windows lays it out.
constexpr FrameLayout kLayout{.window = QRect(100, 50, 400, 300),
                              .border = 8,
                              .bar = QRect(108, 50, 384, 30),
                              .icon = QRect(108, 50, 30, 30),
                              .menus = QRect(138, 55, 100, 20),
                              .minimise = QRect(402, 50, 30, 30),
                              .maximise = QRect(432, 50, 30, 30),
                              .close = QRect(462, 50, 30, 30)};

struct Probe {
    QPoint point;
    FrameArea area;
};

void compare_areas(const FrameLayout& layout, const std::vector<Probe>& probes) {
    for (const Probe& probe : probes) {
        const FrameArea found = hit_area(layout, probe.point);
        QVERIFY2(found == probe.area, qPrintable(u"(%1, %2): area %3, not %4"_s.arg(probe.point.x())
                                                     .arg(probe.point.y())
                                                     .arg(static_cast<int>(found))
                                                     .arg(static_cast<int>(probe.area))));
    }
}

// A plain window with a TitleBar that holds a File menu.
class Barred final {
public:
    Barred() : bar_{&make_child<TitleBar>(window_, window_, icons_)} {
        window_.setMenuWidget(bar_);
        QMenu* const file = bar_->menu_bar().addMenu(u"&File"_s);
        file->setObjectName(u"file"_s);
        file->addAction(u"New"_s);
        window_.resize(kWidth, 300);
    }

    [[nodiscard]] QMainWindow& window() { return window_; }
    [[nodiscard]] TitleBar& bar() const { return *bar_; }
    [[nodiscard]] QAbstractButton* button(const QString& name) const {
        return bar_->findChild<QAbstractButton*>(name);
    }

    static constexpr int kWidth = 700;

private:
    IconSet icons_;
    QMainWindow window_;
    TitleBar* bar_;  // The window's.
};

// A Barred window, shown, with a grip whose system is the test: it counts
// what it is asked for, and does it unless told to refuse. A button fills the
// window under the bar, so that its edges lie over something.
class Gripped final {
public:
    Gripped() {
        contents_ = &make_child<QPushButton>(barred_.window());
        contents_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        barred_.window().setCentralWidget(contents_);
        QObject::connect(contents_, &QPushButton::pressed, contents_,
                         [this] { ++content_presses; });
        make_child<WindowGrip>(barred_.window(), barred_.window(), barred_.bar(),
                               SystemGrip{.move =
                                              [this] {
                                                  ++moves;
                                                  return !refuses;
                                              },
                                          .resize =
                                              [this](Qt::Edges edges) {
                                                  resizes.push_back(edges);
                                                  return !refuses;
                                              },
                                          .refused = [this] { ++refusals; }});
        barred_.window().show();
    }

    [[nodiscard]] QMainWindow& window() { return barred_.window(); }
    [[nodiscard]] TitleBar& bar() const { return barred_.bar(); }
    [[nodiscard]] FrameLayout layout() const { return barred_.bar().frame_layout(); }
    // A point of the bar that is only the bar.
    [[nodiscard]] QPoint caption() const {
        return {layout().minimise.left() - 40, layout().bar.center().y()};
    }

    // The mouse as the system sends it, to the native window (QtTest takes
    // (0, 0) for the middle).
    void press(QPoint at) { QTest::mousePress(native(), Qt::LeftButton, {}, at); }
    void release(QPoint at) { QTest::mouseRelease(native(), Qt::LeftButton, {}, at); }
    void move(QPoint to) { QTest::mouseMove(native(), to); }
    void double_click(QPoint at) { QTest::mouseDClick(native(), Qt::LeftButton, {}, at); }

    int moves = 0;
    std::vector<Qt::Edges> resizes;
    int refusals = 0;
    int content_presses = 0;
    bool refuses = false;

private:
    [[nodiscard]] QWindow* native() { return barred_.window().windowHandle(); }

    Barred barred_;
    QPushButton* contents_ = nullptr;  // The window's.
};

// The shape the pointer has over every widget's own, if any.
std::optional<Qt::CursorShape> pointer() {
    const QCursor* const cursor = QGuiApplication::overrideCursor();
    return cursor == nullptr ? std::nullopt : std::optional{cursor->shape()};
}

QApplication& application() {
    auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (app == nullptr) {
        qFatal("The tests run in a QApplication");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *app;
}

#ifdef Q_OS_WIN
HWND handle_of(const QWidget& window) { return reinterpret_cast<HWND>(window.winId()); }

// How much of the system's frame is above the contents of `window`, in the
// system's pixels: its title bar and top border, or 0 without them.
LONG system_strip(const QWidget& window) {
    RECT whole{};
    POINT client{};
    if (GetWindowRect(handle_of(window), &whole) == FALSE ||
        ClientToScreen(handle_of(window), &client) == FALSE) {
        return -1;
    }
    return client.y - whole.top;
}

// What the system is told is at `point`, in the coordinates of `window`.
LRESULT hit(const QWidget& window, QPoint point) {
    POINT at{};
    ClientToScreen(handle_of(window), &at);
    const double scale = window.devicePixelRatioF();
    return SendMessageW(
        handle_of(window), WM_NCHITTEST, 0,
        MAKELPARAM(at.x + qRound(point.x() * scale), at.y + qRound(point.y() * scale)));
}

// A message about the button Maximise, as the system sends the mouse's.
void to_maximise(const QWidget& window, UINT message) {
    SendMessageW(handle_of(window), message, HTMAXBUTTON, 0);
}
// Whether the system shows a menu while `open`, which returns once that menu
// is closed, runs: looked for, and closed, from the menu's own event loop.
bool opens_a_menu(const QWidget& window, const std::function<void()>& open) {
    bool shown = false;
    QTimer look;
    QObject::connect(&look, &QTimer::timeout, &look, [&shown, &window] {
        GUITHREADINFO thread{};
        thread.cbSize = sizeof(thread);
        if (GetGUIThreadInfo(GetCurrentThreadId(), &thread) != FALSE &&
            (thread.flags & GUI_POPUPMENUMODE) != 0) {
            shown = true;
            SendMessageW(handle_of(window), WM_CANCELMODE, 0, 0);
        }
    });
    look.start(10);
    open();
    return shown;
}
#endif

class WindowFrameTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { QSettings{}.clear(); }
    void cleanup() {
        QSettings{}.clear();
        if (current_theme() != Theme::Green) {
            set_theme(application(), Theme::Green);
        }
    }

    // Each edge resizes from its outermost pixel to the border's depth, and
    // no further in.
    void edges_resize() {
        compare_areas(kLayout, {{{100, 200}, FrameArea::Left},
                                {{107, 200}, FrameArea::Left},
                                {{108, 200}, FrameArea::Client},
                                {{499, 200}, FrameArea::Right},
                                {{492, 200}, FrameArea::Right},
                                {{491, 200}, FrameArea::Client},
                                {{300, 50}, FrameArea::Top},
                                {{300, 57}, FrameArea::Top},
                                {{300, 58}, FrameArea::Caption},
                                {{300, 349}, FrameArea::Bottom},
                                {{300, 342}, FrameArea::Bottom},
                                {{300, 341}, FrameArea::Client}});
    }

    // A corner comes before both of its edges, and reaches along them twice
    // the border's depth.
    void corners_come_before_edges() {
        compare_areas(kLayout, {{{100, 50}, FrameArea::TopLeft},
                                {{115, 50}, FrameArea::TopLeft},
                                {{116, 50}, FrameArea::Top},
                                {{100, 65}, FrameArea::TopLeft},
                                {{100, 66}, FrameArea::Left},
                                {{499, 50}, FrameArea::TopRight},
                                {{484, 50}, FrameArea::TopRight},
                                {{483, 50}, FrameArea::Top},
                                {{499, 65}, FrameArea::TopRight},
                                {{100, 349}, FrameArea::BottomLeft},
                                {{115, 349}, FrameArea::BottomLeft},
                                {{100, 334}, FrameArea::BottomLeft},
                                {{100, 333}, FrameArea::Left},
                                {{499, 349}, FrameArea::BottomRight},
                                {{484, 349}, FrameArea::BottomRight},
                                {{499, 334}, FrameArea::BottomRight}});
    }

    // The bar moves the window but where something is on it: the menus are the
    // window's own, and each button is itself.
    void parts_of_the_bar_are_not_caption() {
        compare_areas(kLayout, {{{300, 65}, FrameArea::Caption},
                                {{120, 65}, FrameArea::SystemMenu},
                                {{140, 65}, FrameArea::Client},
                                {{237, 65}, FrameArea::Client},
                                {{238, 65}, FrameArea::Caption},
                                {{401, 65}, FrameArea::Caption},
                                {{402, 65}, FrameArea::Minimise},
                                {{432, 65}, FrameArea::Maximise},
                                {{470, 66}, FrameArea::Close},
                                {{300, 80}, FrameArea::Client}});
    }

    // A maximised window has no border: its edges are what is on them.
    void a_maximised_window_has_no_edges() {
        FrameLayout layout = kLayout;
        layout.border = 0;
        compare_areas(layout, {{{100, 200}, FrameArea::Client},
                               {{300, 50}, FrameArea::Caption},
                               {{108, 50}, FrameArea::SystemMenu},
                               {{491, 50}, FrameArea::Close},
                               {{300, 349}, FrameArea::Client}});
    }

    void outside_the_window_is_nothing_of_the_frame() {
        compare_areas(kLayout, {{{99, 200}, FrameArea::Client},
                                {{500, 200}, FrameArea::Client},
                                {{300, 49}, FrameArea::Client},
                                {{300, 350}, FrameArea::Client}});
    }

    // The bar lies along the window's top, its parts in it side by side: the
    // icon, the menus, room to hold the window by, and the buttons to the
    // window's right edge.
    void the_bar_reports_its_parts() {
        Barred barred;
        barred.window().show();
        QVERIFY(QTest::qWaitForWindowExposed(&barred.window()));
        const FrameLayout layout = barred.bar().frame_layout();
        QCOMPARE(layout.window, barred.window().rect());
        QCOMPARE(layout.border, 0);
        QCOMPARE(layout.bar.topLeft(), QPoint(0, 0));
        QCOMPARE(layout.bar.width(), Barred::kWidth);
        QCOMPARE(layout.icon.topLeft(), QPoint(0, 0));
        QCOMPARE(layout.menus.left(), layout.icon.right() + 1);
        // No wider than its menus: the bar beside them moves the window.
        QCOMPARE(layout.menus.width(), barred.bar().menu_bar().sizeHint().width());
        QCOMPARE(layout.maximise.left(), layout.minimise.right() + 1);
        QCOMPARE(layout.close.left(), layout.maximise.right() + 1);
        QCOMPARE(layout.close.right(), barred.window().rect().right());
        QCOMPARE(layout.close.height(), layout.bar.height());
    }

    // The title is the window's, with a mark while it is modified, in the
    // middle of the bar while there is room there.
    void the_title_follows_the_window() {
        Barred barred;
        barred.window().setWindowTitle(u"ring.lilivy[*] - Lilivy"_s);
        barred.window().show();
        QVERIFY(QTest::qWaitForWindowExposed(&barred.window()));
        QCOMPARE(barred.bar().shown_title(), u"ring.lilivy - Lilivy"_s);
        QVERIFY(qAbs(barred.bar().title_rect().center().x() - Barred::kWidth / 2) <= 1);

        const auto drawn = [&barred] { return barred.bar().grab().toImage(); };
        const QImage saved = drawn();
        barred.window().setWindowModified(true);
        QCOMPARE(barred.bar().shown_title(), u"ring.lilivy* - Lilivy"_s);
        QVERIFY(drawn() != saved);
        barred.window().setWindowModified(false);
        barred.window().setWindowTitle(u"halo.lilivy[*] - Lilivy"_s);
        QCOMPARE(barred.bar().shown_title(), u"halo.lilivy - Lilivy"_s);
        QVERIFY(drawn() != saved);
    }

    // A title too long for the middle moves off the menus, and one too long
    // for the bar is cut in its middle, which keeps the unsaved mark; it
    // never reaches the menus or the buttons.
    void a_long_title_is_cut_short() {
        Barred barred;
        const TitleBar& bar = barred.bar();
        barred.window().show();
        QVERIFY(QTest::qWaitForWindowExposed(&barred.window()));
        const auto between_the_parts = [&bar] {
            const FrameLayout layout = bar.frame_layout();
            return bar.title_rect().left() > layout.menus.right() &&
                   bar.title_rect().right() < layout.minimise.left();
        };
        // Wider than what is centred between the buttons and their mirror.
        QString title;
        while (QFontMetrics(bar.font()).horizontalAdvance(title) < Barred::kWidth - 250) {
            title += u'n';
        }
        barred.window().setWindowTitle(title);
        QCOMPARE(bar.shown_title(), title);
        QVERIFY(bar.title_rect().center().x() < Barred::kWidth / 2 - 5);
        QVERIFY(between_the_parts());

        barred.window().setWindowTitle(QString(300, u'n') + u"[*] - Lilivy"_s);
        barred.window().setWindowModified(true);
        QVERIFY(bar.shown_title().contains(QChar(0x2026)));
        QVERIFY(bar.shown_title().endsWith(u"* - Lilivy"_s));
        QVERIFY(between_the_parts());
    }

    // The buttons do what they say, and say it to a screen reader: Maximise
    // is Restore while the window is maximised.
    void the_buttons_work_the_window() {
        Barred barred;
        QMainWindow& window = barred.window();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAbstractButton* const minimise = barred.button(u"minimise"_s);
        QAbstractButton* const maximise = barred.button(u"maximise"_s);
        QAbstractButton* const close = barred.button(u"close"_s);
        QVERIFY(minimise != nullptr && maximise != nullptr && close != nullptr);
        QCOMPARE(minimise->accessibleName(), u"Minimize"_s);
        QCOMPARE(maximise->accessibleName(), u"Maximize"_s);
        QCOMPARE(close->accessibleName(), u"Close"_s);

        QTest::mouseClick(maximise, Qt::LeftButton);
        QTRY_VERIFY(window.isMaximized());
        QCOMPARE(maximise->accessibleName(), u"Restore"_s);
        QTest::mouseClick(maximise, Qt::LeftButton);
        QTRY_VERIFY(!window.isMaximized());
        QCOMPARE(maximise->accessibleName(), u"Maximize"_s);
        QTest::mouseClick(minimise, Qt::LeftButton);
        QTRY_VERIFY(window.isMinimized());
        window.showNormal();
        QTest::mouseClick(close, Qt::LeftButton);
        QVERIFY(!window.isVisible());
    }

    // The bar is drawn in the theme's colours, Close in the danger colour
    // under the pointer; and an inactive window's is drawn dimmer.
    void the_bar_is_drawn_in_the_theme() {
        Barred barred;
        QMainWindow& window = barred.window();
        window.setWindowTitle(u"ring.lilivy"_s);
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        QAbstractButton* const close = barred.button(u"close"_s);
        // The bar is drawn under its buttons, which are clear but when lit.
        const auto drawn_at = [&barred](QPoint point) {
            return barred.bar().grab(QRect(point, QSize(1, 1))).toImage().pixelColor(0, 0);
        };
        const QPoint on_close = close->pos() + QPoint(1, 1);
        QCOMPARE(drawn_at({1, 1}), qcolour(Token::BgRaised));
        QCOMPARE(drawn_at(on_close), qcolour(Token::BgRaised));
        close->setAttribute(Qt::WA_UnderMouse, true);
        QCOMPARE(drawn_at(on_close), qcolour(Token::Danger));
        close->setAttribute(Qt::WA_UnderMouse, false);
        QVERIFY(!barred.bar().menu_bar().property("dimmed").toBool());
        const QImage active = barred.bar().grab().toImage();

        QWidget other;
        other.show();
        other.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&other));
        QTRY_VERIFY(barred.bar().menu_bar().property("dimmed").toBool());
        QVERIFY(barred.bar().grab().toImage() != active);
    }

    // Alt and a menu's letter open it from the bar, as from a menu bar.
    void alt_and_a_letter_open_a_menu() {
        Barred barred;
        barred.window().show();
        barred.window().activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&barred.window()));
        auto* const file = barred.window().findChild<QMenu*>(u"file"_s);
        QVERIFY(file != nullptr);
        QTest::keyClick(&barred.window(), Qt::Key_F, Qt::AltModifier);
        QTRY_VERIFY(file->isVisible());
        file->close();
    }

    // The bar moves the window once it is dragged, by its icon too, and not
    // by its menus; a press alone asks for nothing.
    void a_drag_on_the_bar_moves_the_window() {
        Gripped gripped;
        QVERIFY(QTest::qWaitForWindowExposed(&gripped.window()));
        const QPoint drag(QApplication::startDragDistance() + 1, 0);
        const QPoint caption = gripped.caption();
        gripped.press(caption);
        gripped.move(caption + QPoint(1, 0));
        QCOMPARE(gripped.moves, 0);
        gripped.move(caption + drag);
        QCOMPARE(gripped.moves, 1);
        gripped.move(caption + 2 * drag);
        QCOMPARE(gripped.moves, 1);
        gripped.release(caption + 2 * drag);

        const QPoint icon = gripped.layout().icon.center();
        gripped.press(icon);
        gripped.move(icon + drag);
        QCOMPARE(gripped.moves, 2);
        gripped.release(icon + drag);

        const QPoint menu = gripped.layout().menus.center();
        gripped.press(menu);
        gripped.move(menu + drag);
        gripped.release(menu + drag);
        QCOMPARE(gripped.moves, 2);
        QVERIFY(gripped.resizes.empty());
        QCOMPARE(gripped.content_presses, 0);
        QCOMPARE(gripped.refusals, 0);
    }

    // A double-click on the bar maximises the window and restores it, without
    // its clicks being taken for a drag.
    void a_double_click_on_the_bar_maximises() {
        Gripped gripped;
        QMainWindow& window = gripped.window();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        gripped.double_click(gripped.caption());
        QTRY_VERIFY(window.isMaximized());
        // Maximised, it has no edges to resize, and the bar reaches the top.
        gripped.press({window.width() / 2, window.height() - 1});
        gripped.release({window.width() / 2, window.height() - 1});
        QVERIFY(gripped.resizes.empty());
        QCOMPARE(gripped.content_presses, 1);
        gripped.double_click({gripped.caption().x(), 1});
        QTRY_VERIFY(!window.isMaximized());
        QCOMPARE(gripped.moves, 0);
    }

    // A press on an edge or a corner resizes by it at once, whatever is under
    // it, which hears of none; just inside the edge it is the contents'.
    void a_press_on_an_edge_resizes() {
        Gripped gripped;
        QVERIFY(QTest::qWaitForWindowExposed(&gripped.window()));
        const int right = gripped.window().width() - 1;
        const int bottom = gripped.window().height() - 1;
        const int middle = bottom / 2;
        const std::vector<std::pair<QPoint, Qt::Edges>> presses{
            {{0, middle}, Qt::LeftEdge},
            {{right, middle}, Qt::RightEdge},
            {{right / 2, 0}, Qt::TopEdge},
            {{right / 2, bottom}, Qt::BottomEdge},
            {{1, 1}, Qt::TopEdge | Qt::LeftEdge},
            {{right, 0}, Qt::TopEdge | Qt::RightEdge},
            {{0, bottom}, Qt::BottomEdge | Qt::LeftEdge},
            {{right, bottom}, Qt::BottomEdge | Qt::RightEdge},
            {{WindowGrip::kEdge - 1, middle}, Qt::LeftEdge}};
        for (const auto& [point, edges] : presses) {
            gripped.resizes.clear();
            gripped.press(point);
            gripped.release(point);
            QCOMPARE(gripped.resizes, std::vector{edges});
        }
        QCOMPARE(gripped.content_presses, 0);
        gripped.resizes.clear();
        gripped.press({WindowGrip::kEdge, middle});
        gripped.release({WindowGrip::kEdge, middle});
        QVERIFY(gripped.resizes.empty());
        QCOMPARE(gripped.content_presses, 1);
        QCOMPARE(gripped.moves, 0);
    }

    // The pointer over an edge says which way it resizes, and has its own
    // shape again off it, when it leaves the window, and with the window gone.
    void the_pointer_shows_the_edges() {
        std::optional<Gripped> gripped(std::in_place);
        QVERIFY(QTest::qWaitForWindowExposed(&gripped->window()));
        const int right = gripped->window().width() - 1;
        const int bottom = gripped->window().height() - 1;
        const std::vector<std::pair<QPoint, std::optional<Qt::CursorShape>>> places{
            {{0, bottom / 2}, Qt::SizeHorCursor},    {{right / 2, bottom}, Qt::SizeVerCursor},
            {{1, 1}, Qt::SizeFDiagCursor},           {{right, bottom}, Qt::SizeFDiagCursor},
            {{right, 0}, Qt::SizeBDiagCursor},       {{0, bottom}, Qt::SizeBDiagCursor},
            {{right / 2, bottom / 2}, std::nullopt}, {{right, bottom / 2}, Qt::SizeHorCursor}};
        for (const auto& [point, shape] : places) {
            gripped->move(point);
            QCOMPARE(pointer(), shape);
        }
        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(gripped->window().windowHandle(), &leave);
        QCOMPARE(pointer(), std::nullopt);
        gripped->move({0, bottom / 2});
        QCOMPARE(pointer(), Qt::SizeHorCursor);
        gripped.reset();
        QCOMPARE(pointer(), std::nullopt);
    }

    // While a menu is open a press on the bar closes it, and moves nothing.
    // This is Qt's doing, which the grip relies on and has no check of its own
    // for.
    void an_open_menu_keeps_the_mouse() {
        Gripped gripped;
        QVERIFY(QTest::qWaitForWindowExposed(&gripped.window()));
        auto* const file = gripped.window().findChild<QMenu*>(u"file"_s);
        QVERIFY(file != nullptr);
        file->popup(gripped.window().mapToGlobal(QPoint(40, 60)));
        QTRY_VERIFY(file->isVisible());
        gripped.move({0, 150});
        QCOMPARE(pointer(), std::nullopt);
        const QPoint caption = gripped.caption();
        gripped.press(caption);
        gripped.move(caption + QPoint(50, 0));
        gripped.release(caption + QPoint(50, 0));
        QTRY_VERIFY(!file->isVisible());
#ifndef Q_OS_WIN
        // Windows, whose own frame the main window keeps, has Qt send the
        // press again to what was under the menu.
        QCOMPARE(gripped.moves, 0);
#endif
    }

    // A system that refuses is asked once: from then on the frame is its own,
    // and the mouse the widgets'.
    void a_refusal_ends_the_grip() {
        for (const bool by_an_edge : {false, true}) {
            Gripped gripped;
            QVERIFY(QTest::qWaitForWindowExposed(&gripped.window()));
            gripped.refuses = true;
            const QPoint edge(0, gripped.window().height() / 2);
            const QPoint from = by_an_edge ? edge : gripped.caption();
            for (int i = 0; i < 2; ++i) {
                gripped.press(from);
                gripped.move(from + QPoint(50, 0));
                gripped.release(from + QPoint(50, 0));
            }
            QCOMPARE(gripped.refusals, 1);
            QCOMPARE(gripped.moves, by_an_edge ? 0 : 1);
            QCOMPARE(gripped.resizes.size(), by_an_edge ? 1U : 0U);
            gripped.move(edge);
            QCOMPARE(pointer(), std::nullopt);
            gripped.press(edge);
            gripped.release(edge);
            QVERIFY(gripped.content_presses > 0);
        }
    }

    // A dialog that opens while the bar is held keeps the release from the
    // window: the pointer that comes back with no button down drags nothing.
    void a_release_lost_to_a_dialog_moves_nothing() {
        Gripped gripped;
        QVERIFY(QTest::qWaitForWindowExposed(&gripped.window()));
        const QPoint caption = gripped.caption();
        gripped.press(caption);
        QDialog dialog(&gripped.window());
        dialog.setModal(true);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        gripped.release(caption);
        dialog.close();
        gripped.move(caption + QPoint(50, 0));
        QCOMPARE(gripped.moves, 0);
        // Nor does one that comes back with the button down again, pressed in
        // the dialog: a double-click in a list of files closes it at the press.
        gripped.press(caption);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        gripped.release(caption);
        QTest::mousePress(dialog.windowHandle(), Qt::LeftButton);
        dialog.close();
        gripped.move(caption + QPoint(50, 0));
        gripped.release(caption + QPoint(50, 0));
        QCOMPARE(gripped.moves, 0);
        // The grip is as it was: the next drag moves the window.
        gripped.press(caption);
        gripped.move(caption + QPoint(50, 0));
        gripped.release(caption + QPoint(50, 0));
        QCOMPARE(gripped.moves, 1);
    }

    // Some window managers move a window for the mouse and not for a finger:
    // what is refused to a touch does not end the grip.
    void a_refused_touch_keeps_the_frame() {
        Gripped gripped;
        QVERIFY(QTest::qWaitForWindowExposed(&gripped.window()));
        gripped.refuses = true;
        const std::unique_ptr<QPointingDevice> screen(QTest::createTouchDevice());
        QWindow* const native = gripped.window().windowHandle();
        const QPoint edge(2, gripped.window().height() / 2);
        for (const QPoint from : {gripped.caption(), edge}) {
            QTest::touchEvent(native, screen.get()).press(0, from);
            QTest::touchEvent(native, screen.get()).move(0, from + QPoint(50, 0));
            QTest::touchEvent(native, screen.get()).release(0, from + QPoint(50, 0));
        }
        QCOMPARE(gripped.moves, 1);
        QCOMPARE(gripped.resizes.size(), 1U);
        QCOMPARE(gripped.refusals, 0);
        gripped.refuses = false;
        gripped.press(edge);
        gripped.release(edge);
        QCOMPARE(gripped.resizes.size(), 2U);
    }

    // A finger that rests on the screen, on this window or another, makes Qt
    // refuse the mouse too: that does not end the grip either (#205), and a
    // refusal after it is lifted, or taken over by the system, does.
    void a_mouse_refused_under_a_finger_keeps_the_frame() {
        for (const bool cancelled : {false, true}) {
            Gripped gripped;
            QVERIFY(QTest::qWaitForWindowExposed(&gripped.window()));
            QWidget other;
            other.show();
            QVERIFY(QTest::qWaitForWindowExposed(&other));
            gripped.refuses = true;
            const QPoint from = gripped.caption();
            const auto drag = [&gripped, from] {
                gripped.press(from);
                gripped.move(from + QPoint(50, 0));
                gripped.release(from + QPoint(50, 0));
            };
            const std::unique_ptr<QPointingDevice> screen(QTest::createTouchDevice());
            QWindow* const rested_on = other.windowHandle();
            QTest::touchEvent(rested_on, screen.get()).press(0, {20, 20}).press(1, {60, 20});
            drag();
            QCOMPARE(gripped.refusals, 0);
            // One of two: the other is still there.
            QTest::touchEvent(rested_on, screen.get()).stationary(0).release(1, {60, 20});
            drag();
            QCOMPARE(gripped.refusals, 0);
            QCOMPARE(gripped.moves, 2);
            if (cancelled) {
                QTouchEvent cancel(QEvent::TouchCancel, screen.get());
                QCoreApplication::sendEvent(rested_on, &cancel);
            } else {
                QTest::touchEvent(rested_on, screen.get()).release(0, {20, 20});
            }
            drag();
            QCOMPARE(gripped.refusals, 1);
            if (cancelled) {
                // Qt itself did not see the cancel, and holds the finger down.
                QTest::touchEvent(rested_on, screen.get()).release(0, {20, 20});
            }
        }
    }

    // A finger on a touchpad is what moves the mouse, and one that a dialog
    // keeps us from hearing of again is not waited for: a refusal counts.
    void a_mouse_refused_with_no_finger_on_the_screen_counts() {
        using Type = QInputDevice::DeviceType;
        for (const Type type : {Type::TouchPad, Type::TouchScreen}) {
            Gripped gripped;
            QVERIFY(QTest::qWaitForWindowExposed(&gripped.window()));
            gripped.refuses = true;
            const std::unique_ptr<QPointingDevice> device(QTest::createTouchDevice(type));
            QWindow* const native = gripped.window().windowHandle();
            QTest::touchEvent(native, device.get()).press(0, {20, 200});
            if (type == Type::TouchScreen) {
                QDialog dialog(&gripped.window());
                dialog.setModal(true);
                dialog.show();
                QVERIFY(QTest::qWaitForWindowExposed(&dialog));
                // Lifted now, which Qt may keep to itself.
            }
            const QPoint from = gripped.caption();
            gripped.press(from);
            gripped.move(from + QPoint(50, 0));
            gripped.release(from + QPoint(50, 0));
            QCOMPARE(gripped.refusals, 1);
            QTest::touchEvent(native, device.get()).release(0, {20, 200});
        }
    }

    // The main window on Linux has no frame of the system's, and its menus are
    // in the bar. Where no window manager moves it, as here, the first drag
    // gives the frame back to the system: the same window, the bar left with
    // the menus alone.
    void the_main_window_on_linux_is_frameless() {
#ifdef Q_OS_LINUX
        DocumentController document;
        MainWindow window(document);
        QVERIFY(window.windowFlags().testFlag(Qt::FramelessWindowHint));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* const bar = qobject_cast<TitleBar*>(window.menuWidget());
        QVERIFY(bar != nullptr);
        QWindow* const native = window.windowHandle();
        const WId id = window.winId();
        QVERIFY(native->flags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(!bar->shown_title().isEmpty());

        const QPoint caption = bar->title_rect().center();
        QTest::mousePress(native, Qt::LeftButton, {}, caption);
        QVERIFY(native->flags().testFlag(Qt::FramelessWindowHint));
        QTest::mouseMove(native, caption + QPoint(50, 0));
        QTest::mouseRelease(native, Qt::LeftButton, {}, caption + QPoint(50, 0));
        QVERIFY(!window.windowFlags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(!native->flags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(window.isVisible());
        QCOMPARE(window.windowHandle(), native);
        QCOMPARE(window.winId(), id);
        QVERIFY(bar->menu_bar().isVisible());
        QVERIFY(bar->shown_title().isEmpty());
        for (const QString& name : {u"minimise"_s, u"maximise"_s, u"close"_s}) {
            QVERIFY2(!bar->findChild<QAbstractButton*>(name)->isVisible(), qPrintable(name));
        }
#else
        QSKIP("Only on Linux is the window frameless");
#endif
    }

    // The frame the system draws for a window takes the theme's colours when
    // it is shown, and again when the theme changes while it is; a tool
    // window's is KDDockWidgets', and one that is hidden waits.
    void system_frames_take_the_theme() {
        struct Coloured {
            const QWidget* window;
            FrameColours colours;
        };
        std::vector<Coloured> coloured;
        const SystemFrames frames(application(),
                                  [&coloured](const QWidget& window, const FrameColours& colours) {
                                      coloured.push_back({&window, colours});
                                  });
        QDialog dialog;
        make_child<QPushButton>(dialog);
        QWidget tool(nullptr, Qt::Tool);
        QVERIFY(coloured.empty());
        dialog.show();
        tool.show();
        for (const Theme theme : {Theme::Green, Theme::Light, Theme::Blue}) {
            if (theme != Theme::Green) {
                coloured.clear();
                set_theme(application(), theme);
            }
            QVERIFY(!coloured.empty());
            for (const Coloured& each : coloured) {
                QCOMPARE(each.window, &dialog);
            }
            const FrameColours& last = coloured.back().colours;
            QCOMPARE(last.caption, qcolour(Token::BgRaised));
            QCOMPARE(last.text, qcolour(Token::TextSecondary));
            QCOMPARE(last.border, qcolour(Token::BorderSubtle));
        }
        dialog.hide();
        coloured.clear();
        set_theme(application(), Theme::Green);
        QVERIFY(coloured.empty());
    }

    // On Windows a themed application colours its frames so, by one watcher
    // however often it is themed; elsewhere the desktop's are left alone. What
    // Windows is asked for cannot be read back from it.
    void the_application_colours_its_frames_on_windows() {
        apply_theme(application());
        apply_theme(application());
#ifdef Q_OS_WIN
        constexpr qsizetype kWatchers = 1;
#else
        constexpr qsizetype kWatchers = 0;
#endif
        QCOMPARE(application().findChildren<QObject*>(u"system_frames"_s).size(), kWatchers);
    }

    // With `window/frame` set to `system` the main window is as the system
    // makes it, the menus in a plain menu bar.
    void the_system_frame_is_a_setting() {
        QSettings{}.setValue(kFrameSetting, u"system"_s);
        QVERIFY(!draws_own_frame());
        DocumentController document;
        const MainWindow window(document);
        QVERIFY(!window.windowFlags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(window.findChild<TitleBar*>() == nullptr);
        QVERIFY(qobject_cast<QMenuBar*>(window.menuWidget()) != nullptr);
        QVERIFY(window.findChild<QMenu*>(u"file"_s) != nullptr);
        QSettings{}.setValue(kFrameSetting, u"custom"_s);
        QVERIFY(draws_own_frame());
        QSettings{}.remove(kFrameSetting);
        QVERIFY(draws_own_frame());
    }

    // The main window on Windows: its menus are in the bar under their names,
    // the bar starts at the window's top, the size asked for is the size it
    // has, and the system is told what each part of the frame is.
    void the_main_window_draws_its_frame() {
#ifdef Q_OS_WIN
        DocumentController document;
        MainWindow window(document);
        window.resize(1000, 700);
        // From the moment there is a native window, before any of it is seen.
        QCOMPARE(system_strip(window), 0);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCOMPARE(window.size(), QSize(1000, 700));
        const auto* const bar = qobject_cast<TitleBar*>(window.menuWidget());
        QVERIFY(bar != nullptr);
        for (const QString& name : {u"file"_s, u"edit"_s, u"view"_s}) {
            const auto* const menu = bar->findChild<QMenu*>(name);
            QVERIFY2(menu != nullptr, qPrintable(name));
            QVERIFY2(bar->menu_bar().actions().contains(menu->menuAction()), qPrintable(name));
        }
        QCOMPARE(system_strip(window), 0);
        // What the system needs to snap, animate and shade the window.
        const auto style = GetWindowLongPtrW(handle_of(window), GWL_STYLE);
        QVERIFY((style & WS_THICKFRAME) != 0);
        QCOMPARE(style & WS_CAPTION, LONG_PTR{WS_CAPTION});
        QVERIFY((style & WS_MAXIMIZEBOX) != 0);

        const FrameLayout layout = bar->frame_layout();
        QCOMPARE(hit(window, bar->title_rect().center()), LRESULT{HTCAPTION});
        QCOMPARE(hit(window, layout.maximise.center()), LRESULT{HTMAXBUTTON});
        QCOMPARE(hit(window, layout.icon.center()), LRESULT{HTSYSMENU});
        QCOMPARE(hit(window, layout.menus.center()), LRESULT{HTCLIENT});
        QCOMPARE(hit(window, layout.minimise.center()), LRESULT{HTCLIENT});
        QCOMPARE(hit(window, layout.close.center()), LRESULT{HTCLIENT});
        QCOMPARE(hit(window, window.rect().center()), LRESULT{HTCLIENT});
        // The borders at the sides and below are outside the contents.
        const int middle = window.height() / 2;
        QCOMPARE(hit(window, {-2, middle}), LRESULT{HTLEFT});
        QCOMPARE(hit(window, {1, middle}), LRESULT{HTCLIENT});
        QCOMPARE(hit(window, {window.width() + 1, middle}), LRESULT{HTRIGHT});
        QCOMPARE(hit(window, {500, window.height() + 1}), LRESULT{HTBOTTOM});
        QCOMPARE(hit(window, {500, 1}), LRESULT{HTTOP});
        QCOMPARE(hit(window, {-2, 1}), LRESULT{HTTOPLEFT});
        QCOMPARE(hit(window, {window.width() + 1, window.height() + 1}), LRESULT{HTBOTTOMRIGHT});
#else
        QSKIP("Only on Windows does the window draw its own frame");
#endif
    }

    // The size asked for is the size it opens at (#218). The native window is
    // made before the bar is, so Qt placed it with a title bar that was not
    // there, whose height went to the contents. Qt most often makes the window
    // again for the views, and then it was right: CTest runs this once more
    // where Qt does not (`lilivy_ui_tests.window_frame.kept`).
    void the_main_window_opens_at_the_size_asked_for() {
#ifdef Q_OS_WIN
        DocumentController document;
        MainWindow window(document);
        window.resize(1000, 700);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCOMPARE(window.size(), QSize(1000, 700));
#else
        QSKIP("Only on Windows does the window draw its own frame");
#endif
    }

    // Maximised, the window's contents fill the screen but for the taskbar,
    // and no more, and its edges resize nothing; restored, it is as it was.
    void a_maximised_window_fits_its_screen() {
#ifdef Q_OS_WIN
        DocumentController document;
        MainWindow window(document);
        window.resize(1000, 700);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.showMaximized();
        QTRY_VERIFY(IsZoomed(handle_of(window)) != FALSE);
        MONITORINFO screen{};
        screen.cbSize = sizeof(screen);
        QVERIFY(GetMonitorInfoW(MonitorFromWindow(handle_of(window), MONITOR_DEFAULTTONEAREST),
                                &screen) != FALSE);
        RECT client{};
        POINT origin{};
        QVERIFY(GetClientRect(handle_of(window), &client) != FALSE);
        QVERIFY(ClientToScreen(handle_of(window), &origin) != FALSE);
        const QRect contents(origin.x, origin.y, client.right, client.bottom);
        const RECT& work = screen.rcWork;
        const QRect room(QPoint(work.left, work.top), QPoint(work.right - 1, work.bottom - 1));
        QVERIFY2(room.contains(contents), "the contents reach past the work area");
        // All of it, but for the edge left to a taskbar that hides.
        APPBARDATA taskbar{};
        taskbar.cbSize = sizeof(taskbar);
        if ((SHAppBarMessage(ABM_GETSTATE, &taskbar) & ABS_AUTOHIDE) == 0) {
            QCOMPARE(contents, room);
        }
        QCOMPARE(hit(window, {500, 1}), LRESULT{HTCAPTION});
        QCOMPARE(hit(window, {1, window.height() / 2}), LRESULT{HTCLIENT});
        // Its borders are past the screen's edges, over the next screen if there is one.
        QCOMPARE(hit(window, {-2, window.height() / 2}), LRESULT{HTCLIENT});
        window.showNormal();
        QTRY_COMPARE(window.size(), QSize(1000, 700));
#else
        QSKIP("Only on Windows does the window draw its own frame");
#endif
    }

    // The system owns Maximise, so the button hears of the mouse from it: it
    // is lit under the pointer and pressed with it, a release there maximises
    // the window or restores it, and a press that leaves does nothing.
    void maximise_hears_the_system() {
#ifdef Q_OS_WIN
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* const button = window.findChild<QAbstractButton*>(u"maximise"_s);
        QVERIFY(button != nullptr);
        to_maximise(window, WM_NCMOUSEMOVE);
        QVERIFY(button->underMouse());
        QVERIFY(!button->isDown());
        SendMessageW(handle_of(window), WM_NCMOUSEMOVE, HTCAPTION, 0);
        QVERIFY(!button->underMouse());

        to_maximise(window, WM_NCLBUTTONDOWN);
        QVERIFY(button->isDown());
        SendMessageW(handle_of(window), WM_NCMOUSELEAVE, 0, 0);
        QVERIFY(!button->isDown());
        QVERIFY(!button->underMouse());
        to_maximise(window, WM_NCLBUTTONUP);
        QVERIFY(!window.isMaximized());

        to_maximise(window, WM_NCLBUTTONDOWN);
        to_maximise(window, WM_NCLBUTTONUP);
        QTRY_VERIFY(window.isMaximized());
        QVERIFY(!button->isDown());
        to_maximise(window, WM_NCLBUTTONDOWN);
        to_maximise(window, WM_NCLBUTTONUP);
        QTRY_VERIFY(!window.isMaximized());
#else
        QSKIP("Only on Windows does the window draw its own frame");
#endif
    }

    // The press on the icon that closes the system menu does not open it again
    // (#202), though the system leaves it among the window's messages.
    void a_second_press_on_the_icon_closes_the_menu() {
#ifdef Q_OS_WIN
        DocumentController document;
        MainWindow window(document);
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        int opened = 0;
        bool in_menu = false;
        bool pressed = false;
        QTimer look;
        connect(&look, &QTimer::timeout, &look, [&] {
            GUITHREADINFO thread{};
            thread.cbSize = sizeof(thread);
            const bool menu = GetGUIThreadInfo(GetCurrentThreadId(), &thread) != FALSE &&
                              (thread.flags & GUI_POPUPMENUMODE) != 0;
            if (menu && !std::exchange(in_menu, true)) {
                ++opened;
            }
            if (menu && !pressed) {
                pressed = true;
                // A press outside the menu closes it, and is left to come.
                SendMessageW(handle_of(window), WM_CANCELMODE, 0, 0);
                PostMessageW(handle_of(window), WM_NCLBUTTONDOWN, HTSYSMENU, 0);
            }
            in_menu = menu;
            if (menu && opened > 1) {
                SendMessageW(handle_of(window), WM_CANCELMODE, 0, 0);
            }
        });
        look.start(10);
        SendMessageW(handle_of(window), WM_NCLBUTTONDOWN, HTSYSMENU, 0);
        QTest::qWait(200);
        look.stop();
        QCOMPARE(opened, 1);
#else
        QSKIP("Only on Windows does the window draw its own frame");
#endif
    }

    // The window's system menu opens from its icon, from a right click on the
    // bar and from Alt+Space, and not from a right click on Maximise.
    void the_system_menu_opens_from_the_bar() {
#ifdef Q_OS_WIN
        DocumentController document;
        MainWindow window(document);
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        const auto send = [&window](UINT message, WPARAM part) {
            return [&window, message, part] { SendMessageW(handle_of(window), message, part, 0); };
        };
        QVERIFY(opens_a_menu(window, send(WM_NCLBUTTONDOWN, HTSYSMENU)));
        QVERIFY(opens_a_menu(window, send(WM_NCRBUTTONUP, HTCAPTION)));
        QVERIFY(opens_a_menu(window, send(WM_SYSCHAR, VK_SPACE)));
        QVERIFY(!opens_a_menu(window, send(WM_NCRBUTTONUP, HTMAXBUTTON)));
#else
        QSKIP("Only on Windows does the window draw its own frame");
#endif
    }
};

}  // namespace

std::unique_ptr<QObject> make_window_frame_tests() { return std::make_unique<WindowFrameTest>(); }

}  // namespace lilivy::ui::test

#include "window_frame_test.moc"
