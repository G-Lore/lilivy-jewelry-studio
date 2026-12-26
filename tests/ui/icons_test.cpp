// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/icons.hpp"

#include <QApplication>
#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QRegularExpression>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <vector>

#include "lilivy/ui/theme.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

// The chrome icons drawn so far: the Layers panel and the title bars
// show all but `chevron-down`, which waits for the drop-down menus to come.
const QStringList kChromeIcons{u"layer-visible"_s,  u"layer-hidden"_s,    u"layer-locked"_s,
                               u"layer-unlocked"_s, u"layer-current"_s,   u"add"_s,
                               u"remove"_s,         u"chevron-down"_s,    u"dock-close"_s,
                               u"dock-float"_s,     u"window-minimise"_s, u"window-maximise"_s,
                               u"window-restore"_s};

// The only colours a file may hold, spelled as IconSet replaces them.
const QStringList kAuthoredColours{u"#262D1C"_s, u"#7D914D"_s};

// Whether any pixel of `pixmap` is not fully transparent.
bool has_ink(const QPixmap& pixmap) {
    const QImage image = pixmap.toImage();
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixelColor(x, y).alpha() > 0) {
                return true;
            }
        }
    }
    return false;
}

// An icon file with every picture of `icon`, each a PNG: a header of three
// 16-bit numbers (0, 1 and how many), an entry of 16 bytes for each, whose
// last two 32-bit numbers are its size and its place in the file, the PNGs.
constexpr qsizetype kIconHeader = 6;
constexpr qsizetype kIconEntry = 16;

QByteArray icon_file(const QIcon& icon) {
    QByteArray head;
    QByteArray pictures;
    QDataStream out(&head, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out << quint16{0} << quint16{1} << static_cast<quint16>(kApplicationIconSizes.size());
    const qsizetype start =
        kIconHeader + (kIconEntry * static_cast<qsizetype>(kApplicationIconSizes.size()));
    for (const int size : kApplicationIconSizes) {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        icon.pixmap(QSize(size, size), 1.0).save(&buffer, "PNG");
        // A side of 256 is written as 0.
        const auto side = static_cast<quint8>(size % 256);
        out << side << side << quint8{0} << quint8{0} << quint16{1} << quint16{32}
            << static_cast<quint32>(png.size()) << static_cast<quint32>(start + pictures.size());
        pictures += png;
    }
    return head + pictures;
}

// The pictures in such a file.
std::vector<QImage> pictures_of(const QByteArray& file) {
    QDataStream in(file);
    in.setByteOrder(QDataStream::LittleEndian);
    quint16 zero = 0;
    quint16 kind = 0;
    quint16 count = 0;
    in >> zero >> kind >> count;
    std::vector<QImage> pictures;
    for (int i = 0; i < count; ++i) {
        quint32 size = 0;
        quint32 place = 0;
        in.skipRawData(8);
        in >> size >> place;
        pictures.push_back(QImage::fromData(file.mid(place, size), "PNG"));
    }
    return pictures;
}

// The largest difference between two pictures of one size, in any channel of
// any pixel, a colour counted as far as it is opaque.
int difference(const QImage& one, const QImage& other) {
    const QImage a = one.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage b = other.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int most = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y);
            const QRgb q = b.pixel(x, y);
            most = std::max({most, qAbs(qRed(p) - qRed(q)), qAbs(qGreen(p) - qGreen(q)),
                             qAbs(qBlue(p) - qBlue(q)), qAbs(qAlpha(p) - qAlpha(q))});
        }
    }
    return most;
}

class IconsTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Every chrome icon is in the resources.
    void chrome_icons_exist() {
        for (const QString& name : kChromeIcons) {
            QVERIFY2(QFile::exists(u":/lilivy/icons/"_s + name + u".svg"_s), qPrintable(name));
        }
    }

    // Every file keeps the style guide's rules that IconSet relies on: a
    // 24-unit view box, one stroke width (the one it sets), the two
    // authored colours and no other (any other would never be tinted), no
    // text and no raster.
    void every_file_follows_the_style_guide() {
        const QDir folder(u":/lilivy/icons"_s);
        const QStringList files = folder.entryList({u"*.svg"_s}, QDir::Files);
        QVERIFY(files.size() >= kChromeIcons.size());
        static const QRegularExpression colour(u"#[0-9A-Fa-f]{3,8}\\b"_s);
        // Plain literals: moc misreads a raw string that holds a lone quote.
        static const QRegularExpression paint(
            u"(?:fill|stroke|stop-color|color)\\s*[=:]\\s*\"?([^\";\\s]+)"_s);
        for (const QString& name : files) {
            QFile file(folder.filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QString svg = QString::fromUtf8(file.readAll());
            QVERIFY2(svg.contains(u"viewBox=\"0 0 24 24\""_s), qPrintable(name));
            QVERIFY2(svg.count(u"stroke-width"_s) == 1, qPrintable(name));
            QVERIFY2(!svg.contains(u"<text"_s) && !svg.contains(u"<image"_s), qPrintable(name));
            QVERIFY2(!svg.contains(u"rgb("_s) && !svg.contains(u"hsl("_s), qPrintable(name));
            for (auto match = colour.globalMatch(svg); match.hasNext();) {
                const QString found = match.next().captured();
                QVERIFY2(kAuthoredColours.contains(found), qPrintable(name + u": "_s + found));
            }
            for (auto match = paint.globalMatch(svg); match.hasNext();) {
                const QString value = match.next().captured(1);
                QVERIFY2(value == u"none"_s || kAuthoredColours.contains(value),
                         qPrintable(name + u": "_s + value));
            }
        }
    }

    // Every icon renders something at each size, and its disabled form
    // differs from its normal one: the tint found the colours. A selected
    // row shows the normal tint, not Qt's darkened copy of it.
    void icons_render_and_tint() {
        const IconSet icons;
        for (const QString& name : kChromeIcons) {
            const QIcon icon = icons.icon(name.toStdString());
            QVERIFY2(!icon.isNull(), qPrintable(name));
            for (const int size : kIconSizes) {
                const QPixmap normal = icon.pixmap(QSize(size, size), 1.0, QIcon::Normal);
                const QPixmap disabled = icon.pixmap(QSize(size, size), 1.0, QIcon::Disabled);
                QVERIFY2(has_ink(normal), qPrintable(name));
                QVERIFY2(has_ink(disabled), qPrintable(name));
                QVERIFY2(normal.toImage() != disabled.toImage(), qPrintable(name));
                const QPixmap selected = icon.pixmap(QSize(size, size), 1.0, QIcon::Selected);
                QVERIFY2(selected.toImage() == normal.toImage(), qPrintable(name));
            }
        }
    }

    // An icon handed out before a change of theme is drawn in the new one
    // after it, in each of its looks, and in the old one's pixels again
    // once that is back: buttons keep the icon they were given.
    void icons_follow_the_theme() {
        auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
        QVERIFY(app != nullptr);
        const IconSet icons;
        const QIcon icon = icons.icon("layer-current");
        const auto looks = [&icon] {
            const QSize size(kPanelIconSize, kPanelIconSize);
            return std::array{icon.pixmap(size, 1.0, QIcon::Normal).toImage(),
                              icon.pixmap(size, 1.0, QIcon::Normal, QIcon::On).toImage(),
                              icon.pixmap(size, 1.0, QIcon::Disabled).toImage()};
        };
        const auto green = looks();
        set_theme(*app, Theme::Light);
        const auto light = looks();
        set_theme(*app, Theme::Green);
        const auto again = looks();
        for (std::size_t look = 0; look < green.size(); ++look) {
            QVERIFY2(green.at(look) != light.at(look), qPrintable(QString::number(look)));
            QVERIFY2(green.at(look) == again.at(look), qPrintable(QString::number(look)));
        }
        QVERIFY(green.at(0) != green.at(1));  // Checked has an accent of its own.
    }

    // An icon is rendered for the pixel ratio asked for, not scaled to it.
    void icons_render_at_the_pixel_ratio() {
        const IconSet icons;
        const QPixmap sharp = icons.icon("add").pixmap(QSize(kPanelIconSize, kPanelIconSize), 2.0);
        QCOMPARE(sharp.size(), QSize(2 * kPanelIconSize, 2 * kPanelIconSize));
        QCOMPARE(sharp.devicePixelRatio(), 2.0);
        QVERIFY(has_ink(sharp));
    }

    // lilivy.exe's icon file holds what the brand's SVGs render to, at every
    // size. After a change to either SVG, run this test once with
    // LILIVY_WRITE_APP_ICON=1 set, which writes the file anew.
    void the_icon_file_is_the_brands() {
        const QIcon icon = application_icon();
        QFile file(QStringLiteral(LILIVY_APP_ICON_PATH));
        if (qEnvironmentVariableIsSet("LILIVY_WRITE_APP_ICON")) {
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(icon_file(icon));
            file.close();
        }
        QVERIFY(file.open(QIODevice::ReadOnly));
        const std::vector<QImage> pictures = pictures_of(file.readAll());
        QCOMPARE(pictures.size(), kApplicationIconSizes.size());
        for (std::size_t i = 0; i < pictures.size(); ++i) {
            const QSize size(kApplicationIconSizes.at(i), kApplicationIconSizes.at(i));
            QCOMPARE(pictures.at(i).size(), size);
            // Each compiler rounds the coverage of an edge in its own way.
            const int most = difference(pictures.at(i), icon.pixmap(size, 1.0).toImage());
            QVERIFY2(most <= 8, qPrintable(u"%1 px: %2 apart"_s.arg(size.width()).arg(most)));
        }
    }

    // Up to 32 pixels the icon is the brand's small one, which has no leaf.
    void small_sizes_are_the_brands_small_icon() {
        const QIcon icon = application_icon();
        const QColor leaf(0xA6, 0xB3, 0x70);
        const auto has_leaf = [&icon, &leaf](int size) {
            const QImage image = icon.pixmap(QSize(size, size), 1.0).toImage();
            for (int y = 0; y < image.height(); ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    if (image.pixelColor(x, y) == leaf) {
                        return true;
                    }
                }
            }
            return false;
        };
        QVERIFY(!has_leaf(32));
        QVERIFY(has_leaf(48));
    }

    // A name with no file gives a null icon, and a warning.
    void unknown_icon_is_null() {
        const IconSet icons;
        QTest::ignoreMessage(QtWarningMsg, "Icons: there is no icon :/lilivy/icons/no-such.svg");
        QVERIFY(icons.icon("no-such").isNull());
    }
};

}  // namespace

std::unique_ptr<QObject> make_icons_tests() { return std::make_unique<IconsTest>(); }

}  // namespace lilivy::ui::test

#include "icons_test.moc"
