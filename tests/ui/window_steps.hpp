// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What a test of a whole main window does and reads, as a user would:
// types a line into the Command panel, reads its log and the Properties
// panel, clicks in the Top view. Shared by the suites that drive a window
// end to end.

#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QtLogging>

#include <string>
#include <utility>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/properties_panel.hpp"
#include "lilivy/ui/selection.hpp"

namespace lilivy::ui::test {

/// A move or click in the Top view straight down onto its plane at (`x`,
/// `y`); with no objects in the document, nothing reads the projection.
inline PickRequest top_click(float x, float y) {
    return {.view = core::StandardView::Top,
            .ray = {.origin = {.x = x, .y = y, .z = 10.0F}, .direction = {.x = 0, .y = 0, .z = -1}},
            .view_projection = core::Mat4::identity(),
            .width = 100.0F,
            .height = 100.0F,
            .x = 50.0F,
            .y = 50.0F};
}

/// A click in the Top view at (`x`, `y`), its ray coming down from well
/// above a ring on the finger's axis.
inline PickRequest click_from_above(float x, float y) {
    PickRequest request = top_click(x, y);
    request.ray.origin.z = 50.0F;
    return request;
}

/// The Properties panel's label named `name`.
inline QString properties_text(const MainWindow& window, const QString& name) {
    const auto* panel = window.findChild<PropertiesPanel*>();
    const auto* label = panel == nullptr ? nullptr : panel->findChild<QLabel*>(name);
    if (label == nullptr) {
        qFatal("Properties has no %s", qUtf8Printable(name));
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return label->text();
}

/// What `shape` weighs cast in `alloy`, as Properties and the print report
/// show it.
inline QString weight_of(const geometry::Shape& shape, core::Alloy alloy) {
    const double grams = core::casting_weight(geometry::volume(shape).value_or(0.0), alloy).value();
    return QLocale().toString(grams, 'f', 2);
}

/// What a user does: types `line` into the Command panel's line and
/// presses Enter.
inline void type_line(const CommandPanel& panel, const QString& line) {
    auto* input = panel.findChild<QLineEdit*>(QStringLiteral("command_input"));
    if (input == nullptr) {
        qFatal("The command panel has no command_input");
        std::unreachable();
    }
    QTest::keyClicks(input, line);
    QTest::keyClick(input, Qt::Key_Return);
}

/// The last line of the Command panel's log.
inline QString last_logged(const CommandPanel& panel) {
    const auto* log = panel.findChild<QPlainTextEdit*>(QStringLiteral("command_log"));
    if (log == nullptr) {
        qFatal("The command panel has no command_log");
        std::unreachable();
    }
    return log->toPlainText().split(u'\n').last();
}

/// What the undo history and a file must give back: each object's name
/// and role, in order.
inline std::vector<std::pair<std::string, core::ObjectRole>> named_roles(
    const DocumentController& document) {
    std::vector<std::pair<std::string, core::ObjectRole>> all;
    for (const geometry::Object& object : document.document().model().objects()) {
        all.emplace_back(object.name, object.role);
    }
    return all;
}

}  // namespace lilivy::ui::test
