// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/icons.hpp"

#include <QByteArray>
#include <QByteArrayView>
#include <QFile>
#include <QGuiApplication>
#include <QIconEngine>
#include <QList>
#include <QPaintDevice>
#include <QPainter>
#include <QPixmap>
#include <QRect>
#include <QRectF>
#include <QRegularExpression>
#include <QSize>
#include <QString>
#include <QSvgRenderer>
#include <QtLogging>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>

#include "lilivy/ui/theme.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The two colours a file is drawn in: the brand's Ink and Stem, so that it
/// previews correctly in any viewer, on a light background.
constexpr auto kAuthoredInk = "#262D1C";
constexpr auto kAuthoredAccent = "#7D914D";

/// The width of a file's grid, in its own units.
constexpr double kGridUnits = 24.0;

/// The largest size the brand's small icon is for (`docs/brand/README.md`).
constexpr int kLargestSmallIcon = 32;

/// How wide the stroke is drawn, in pixels: at the ribbon's size, in
/// proportion above it, and at every smaller size.
constexpr double kRibbonStroke = 2.0;
constexpr double kSmallStroke = 1.5;

double stroke_pixels(int size) {
    return size < kRibbonIconSize ? kSmallStroke : kRibbonStroke * size / kRibbonIconSize;
}

/// The three ways an icon is drawn. A hovered or a selected one is drawn as
/// a normal one: Qt would darken it with the highlight colour.
enum class Look : std::uint8_t { Normal, Checked, Disabled };

Look look_of(QIcon::Mode mode, QIcon::State state) {
    if (mode == QIcon::Disabled) {
        return Look::Disabled;
    }
    return state == QIcon::On ? Look::Checked : Look::Normal;
}

/// What the two authored colours become in one look.
struct Tint {
    Token ink;
    Token accent;
};

Tint tint_of(Look look) {
    switch (look) {
        case Look::Normal:
            return {.ink = Token::TextPrimary, .accent = Token::Accent};
        case Look::Checked:
            return {.ink = Token::TextPrimary, .accent = Token::AccentStrong};
        case Look::Disabled:
            return {.ink = Token::TextDisabled, .accent = Token::TextDisabled};
    }
    std::unreachable();
}

/// `source` with its authored colours replaced by the current theme's, as
/// `look` says, and its stroke width set for `size` pixels.
QByteArray tinted(const QString& source, Look look, int size) {
    const Tint tint = tint_of(look);
    QString svg = source;
    svg.replace(QLatin1StringView(kAuthoredInk), qcolour(tint.ink).name());
    svg.replace(QLatin1StringView(kAuthoredAccent), qcolour(tint.accent).name());
    const double units = stroke_pixels(size) * kGridUnits / static_cast<double>(size);
    static const QRegularExpression width(uR"(stroke-width="[^"]*")"_s);
    svg.replace(width, u"stroke-width=\"%1\""_s.arg(units));
    return svg.toUtf8();
}

/// One icon's file and what has been rendered of it so far, shared by every
/// copy of its `QIcon`.
class Drawing final {
public:
    explicit Drawing(QString source) : source_{std::move(source)} {}

    /// The icon in the current theme, in a square of `size` pixels at
    /// `ratio` device pixels each: rendered at its first request, then kept.
    [[nodiscard]] QPixmap pixmap(int size, double ratio, Look look) {
        const auto pixels = static_cast<int>(std::lround(static_cast<double>(size) * ratio));
        if (pixels <= 0) {
            return {};
        }
        const Key key{current_theme(), size, pixels, look};
        if (const auto found = rendered_.find(key); found != rendered_.end()) {
            return found->second;
        }
        QSvgRenderer renderer(tinted(source_, look, size));
        QPixmap pixmap(pixels, pixels);
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter, QRectF(0, 0, size, size));
        painter.end();
        rendered_.emplace(key, pixmap);
        return pixmap;
    }

private:
    /// The theme, the size, the device pixels a side, and the look.
    using Key = std::tuple<Theme, int, int, Look>;

    QString source_;
    std::map<Key, QPixmap> rendered_;
};

/// The side of the square an icon fills in `size`.
int side_of(const QSize& size) { return std::min(size.width(), size.height()); }

/// Draws a `Drawing` in the theme of the moment, so that an icon handed out
/// before a change of theme follows it (ADR029).
class TintedIconEngine final : public QIconEngine {
public:
    explicit TintedIconEngine(std::shared_ptr<Drawing> drawing) : drawing_{std::move(drawing)} {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode,
               QIcon::State state) override {
        const int side = side_of(rect.size());
        QRect square(0, 0, side, side);
        square.moveCenter(rect.center());
        const QPaintDevice* device = painter->device();
        const double ratio =
            device != nullptr ? device->devicePixelRatio() : qGuiApp->devicePixelRatio();
        painter->drawPixmap(square, drawing_->pixmap(side, ratio, look_of(mode, state)));
    }

    [[nodiscard]] QSize actualSize(const QSize& size, QIcon::Mode /*mode*/,
                                   QIcon::State /*state*/) override {
        return {side_of(size), side_of(size)};
    }

    [[nodiscard]] QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        return drawing_->pixmap(side_of(size), 1.0, look_of(mode, state));
    }

    [[nodiscard]] QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state,
                                       qreal scale) override {
        return drawing_->pixmap(side_of(size), scale, look_of(mode, state));
    }

    [[nodiscard]] QList<QSize> availableSizes(QIcon::Mode /*mode*/,
                                              QIcon::State /*state*/) override {
        QList<QSize> sizes;
        for (const int size : kIconSizes) {
            sizes.emplaceBack(size, size);
        }
        return sizes;
    }

    [[nodiscard]] QString key() const override { return u"lilivy-tinted"_s; }

    // Qt documents that the QIcon asking for the clone owns it.
    [[nodiscard]] QIconEngine* clone() const override {
        return std::make_unique<TintedIconEngine>(drawing_).release();
    }

private:
    std::shared_ptr<Drawing> drawing_;
};

}  // namespace

QIcon application_icon() {
    QSvgRenderer small(u":/lilivy/brand/icon-small.svg"_s);
    QSvgRenderer large(u":/lilivy/brand/app-icon.svg"_s);
    QIcon icon;
    for (const int size : kApplicationIconSizes) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        (size <= kLargestSmallIcon ? small : large).render(&painter, QRectF(0, 0, size, size));
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

QIcon IconSet::icon(std::string_view name) const {
    if (const auto found = icons_.find(name); found != icons_.end()) {
        return found->second;
    }
    const QString path = u":/lilivy/icons/"_s + QString::fromUtf8(QByteArrayView(name)) + u".svg"_s;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("Icons: there is no icon %s", qUtf8Printable(path));
        return {};
    }
    const QByteArray svg = file.readAll();
    if (!QSvgRenderer(svg).isValid()) {
        qWarning("Icons: Qt Svg cannot read %s", qUtf8Printable(path));
        return {};
    }
    // QIcon takes the engine over and deletes it, as it documents.
    const QIcon icon(
        std::make_unique<TintedIconEngine>(std::make_shared<Drawing>(QString::fromUtf8(svg)))
            .release());
    icons_.emplace(std::string(name), icon);
    return icon;
}

}  // namespace lilivy::ui
