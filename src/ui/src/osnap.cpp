// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/osnap.hpp"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QSettings>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <algorithm>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "lilivy/core/snap.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/selection.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// What names `kind` in object names and settings keys: fixed, unlike the
/// name a user sees, which is translated.
QString key_of(core::SnapKind kind) {
    switch (kind) {
        case core::SnapKind::End:
            return u"end"_s;
        case core::SnapKind::Mid:
            return u"mid"_s;
        case core::SnapKind::Centre:
            return u"centre"_s;
        case core::SnapKind::Near:
            return u"near"_s;
        case core::SnapKind::Point:
            return u"point"_s;
        case core::SnapKind::Quad:
            return u"quad"_s;
    }
    std::unreachable();
}

QString setting_of(core::SnapKind kind) { return u"osnap/"_s + key_of(kind); }

}  // namespace

QString snap_kind_name(core::SnapKind kind) {
    switch (kind) {
        case core::SnapKind::End:
            return QCoreApplication::translate("lilivy::ui::Osnap", "End");
        case core::SnapKind::Mid:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Mid");
        case core::SnapKind::Centre:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Centre");
        case core::SnapKind::Near:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Near");
        case core::SnapKind::Point:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Point");
        case core::SnapKind::Quad:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Quad");
    }
    std::unreachable();
}

OsnapBar::OsnapBar() {
    auto& row = make_child<QHBoxLayout>(*this);
    setLayout(&row);
    row.setContentsMargins(0, 0, 0, 0);
    const QString title = tr("Osnap:");
    row.addWidget(&make_child<QLabel>(*this, title));
    const QSettings settings;
    for (const core::SnapKind kind : core::kSnapKinds) {
        const bool on = settings.value(setting_of(kind), true).toBool();
        kinds_.set(kind, on);
        auto& button = make_child<QToolButton>(*this);
        button.setObjectName(u"osnap_"_s + key_of(kind));
        button.setText(snap_kind_name(kind));
        button.setCheckable(true);
        button.setChecked(on);
        // A toggle chip: its look is the theme's (`theme_stylesheet`).
        button.setProperty("chip", true);
        connect(&button, &QToolButton::toggled, this,
                [this, kind](bool checked) { toggled(kind, checked); });
        row.addWidget(&button);
    }
}

void OsnapBar::toggled(core::SnapKind kind, bool on) {
    kinds_.set(kind, on);
    QSettings settings;
    settings.setValue(setting_of(kind), on);
    Q_EMIT this->kinds_changed(active_kinds());
}

void OsnapBar::set_enabled(bool enabled) {
    enabled_ = enabled;
    // The buttons alone: the label stays readable, and says what the row is.
    for (QToolButton* button : findChildren<QToolButton*>(Qt::FindDirectChildrenOnly)) {
        button->setEnabled(enabled);
    }
    Q_EMIT this->kinds_changed(active_kinds());
}

std::optional<core::Snap> snap_at(const geometry::Document& document, const PickRequest& request,
                                  core::SnapKindSet kinds,
                                  std::span<const geometry::ObjectId> excluded) {
    std::vector<core::SnapSource> sources;
    for (const geometry::Object& object : document.model().objects()) {
        // A locked object is drawn, and snaps; a hidden one does neither.
        if (document.layers().is_visible(object.layer) &&
            !std::ranges::contains(excluded, object.id)) {
            sources.push_back({.candidates = object.snaps, .lines = object.edges.edges});
        }
    }
    const core::SnapQuery query{.view_projection = request.view_projection,
                                .width = request.width,
                                .height = request.height,
                                .x = request.x,
                                .y = request.y,
                                .radius = kSnapRadius,
                                .enabled = kinds};
    return core::find_snap(sources, query);
}

}  // namespace lilivy::ui
