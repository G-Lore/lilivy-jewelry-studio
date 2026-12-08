// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/icons.hpp"

#include <QByteArray>
#include <QByteArrayView>
#include <QColor>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QPixmap>
#include <QRectF>
#include <QRegularExpression>
#include <QScreen>
#include <QString>
#include <QSvgRenderer>
#include <QtLogging>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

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

/// How wide the stroke is drawn, in pixels, at each of `kIconSizes`.
constexpr std::array kStrokePixels{1.5, 1.5, 2.0};
static_assert(kStrokePixels.size() == kIconSizes.size());

/// What the two authored colours become in one rendering of an icon.
struct Tint {
    Token ink;
    Token accent;
};

/// The two renderings an icon is drawn in: normal, which a selected row
/// shows too (without a pixmap of its own, Qt would darken the normal one
/// with the highlight colour), and checked (`QIcon::On`). The disabled form,
/// both colours `text.disabled`, is the normal one's silhouette in that
/// colour, with no third rendering: rendering is what an icon costs, and
/// a window renders every icon it shows as it opens.
constexpr Tint kNormal{.ink = Token::TextPrimary, .accent = Token::Accent};
constexpr Tint kChecked{.ink = Token::TextPrimary, .accent = Token::AccentStrong};

/// Device pixel ratios closer than this are the same.
constexpr double kRatioTolerance = 1e-6;

/// The device pixel ratios of the application's screens, 1 always among
/// them: an icon is rendered once for each.
std::vector<double> pixel_ratios() {
    std::vector<double> ratios{1.0};
    for (const QScreen* screen : QGuiApplication::screens()) {
        const double ratio = screen->devicePixelRatio();
        if (std::ranges::none_of(ratios, [ratio](double known) {
                return std::abs(known - ratio) < kRatioTolerance;
            })) {
            ratios.push_back(ratio);
        }
    }
    return ratios;
}

/// `source` with its authored colours replaced as `tint` says, and its
/// stroke width set to draw `stroke_pixels` wide at `size` pixels.
QByteArray tinted(const QString& source, const Tint& tint, int size, double stroke_pixels) {
    QString svg = source;
    svg.replace(QLatin1StringView(kAuthoredInk), qcolour(tint.ink).name());
    svg.replace(QLatin1StringView(kAuthoredAccent), qcolour(tint.accent).name());
    const double units = stroke_pixels * kGridUnits / static_cast<double>(size);
    static const QRegularExpression width(uR"(stroke-width="[^"]*")"_s);
    svg.replace(width, u"stroke-width=\"%1\""_s.arg(units));
    return svg.toUtf8();
}

/// What `renderer` draws in a square of `size` pixels at `ratio`.
QPixmap rendered_at(QSvgRenderer& renderer, int size, double ratio) {
    const auto pixels = static_cast<int>(std::lround(static_cast<double>(size) * ratio));
    QPixmap pixmap(pixels, pixels);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, size, size));
    painter.end();
    return pixmap;
}

/// `pixmap`'s shape, every pixel `colour` at the pixel's own coverage.
QPixmap silhouette(const QPixmap& pixmap, const QColor& colour) {
    QPixmap shape = pixmap;
    QPainter painter(&shape);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(shape.rect(), colour);
    painter.end();
    return shape;
}

}  // namespace

QIcon IconSet::icon(std::string_view name) const {
    if (const auto found = rendered_.find(name); found != rendered_.end()) {
        return found->second;
    }
    const QString path = u":/lilivy/icons/"_s + QString::fromUtf8(QByteArrayView(name)) + u".svg"_s;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("Icons: there is no icon %s", qUtf8Printable(path));
        return {};
    }
    const QString source = QString::fromUtf8(file.readAll());

    QIcon icon;
    const std::vector<double> ratios = pixel_ratios();
    const QColor disabled = qcolour(Token::TextDisabled);
    for (std::size_t index = 0; index < kIconSizes.size(); ++index) {
        const int size = kIconSizes.at(index);
        const double stroke = kStrokePixels.at(index);
        QSvgRenderer normal(tinted(source, kNormal, size, stroke));
        QSvgRenderer checked(tinted(source, kChecked, size, stroke));
        if (!normal.isValid() || !checked.isValid()) {
            qWarning("Icons: Qt Svg cannot read %s", qUtf8Printable(path));
            return {};
        }
        for (const double ratio : ratios) {
            const QPixmap off = rendered_at(normal, size, ratio);
            const QPixmap on = rendered_at(checked, size, ratio);
            const QPixmap greyed = silhouette(off, disabled);
            icon.addPixmap(off, QIcon::Normal, QIcon::Off);
            icon.addPixmap(off, QIcon::Selected, QIcon::Off);
            icon.addPixmap(on, QIcon::Normal, QIcon::On);
            icon.addPixmap(on, QIcon::Selected, QIcon::On);
            icon.addPixmap(greyed, QIcon::Disabled, QIcon::Off);
            icon.addPixmap(greyed, QIcon::Disabled, QIcon::On);
        }
    }
    rendered_.emplace(std::string(name), icon);
    return icon;
}

}  // namespace lilivy::ui
