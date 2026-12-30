// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>

#include <optional>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/gumball.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/viewport_grid.hpp"

class QEvent;

namespace lilivy::ui {

/// The gumball: an on-screen manipulator that moves, turns and scales the
/// selection, drawn by every view (`Viewport::set_gumball`) at the centre
/// of the selected objects' bounds while something is selected, no command
/// waits and no form is open (`stand_aside`).
///
/// A drag of a handle previews: every view draws the selected objects
/// placed by the drag's transform (`Viewport::set_preview`, a model
/// matrix), and the gumball with them, while the document stays as it
/// was, so nothing is read or meshed again during the drag. The cursor
/// snaps (`snap_at`, the panel's snap kinds, the selected objects left
/// out), and the view marks the snap. The release pushes one edit, one
/// undo step (`placement_edit`); a release where the cursor never left
/// Qt's drag distance of the press, or with no transform yet, pushes
/// nothing. If the document refuses the edit (an object on a locked
/// layer), the preview ends and nothing changes. Esc during a drag
/// cancels it: nothing is pushed, and the preview ends.
///
/// A plain QObject; `document`, `viewports` and `commands` must outlive it.
class Gumball final : public QObject {
    Q_OBJECT

public:
    Gumball(DocumentController& document, ViewportGrid& viewports, CommandPanel& commands);

    /// Whether a drag is going on.
    [[nodiscard]] bool dragging() const noexcept { return drag_.has_value(); }

    /// Shows the gumball where it belongs, or never (the status bar's
    /// Gumball chip). Turning it off ends a drag going on, as Esc does.
    void set_enabled(bool enabled);

    /// Ends a drag going on, if any, pushing nothing, as Esc does: before
    /// something that takes the mouse from the views, such as a modal
    /// question, which would get the release.
    void cancel_drag();

    /// Whether the gumball is shown where it belongs.
    [[nodiscard]] bool gumball_enabled() const noexcept { return enabled_; }

    /// Hides the gumball, ending a drag going on, until `stand_back`: a form
    /// is open, whose clicks in the views its handles would take. The switch
    /// (`set_enabled`) stays as it is.
    void stand_aside();
    void stand_back();

Q_SIGNALS:
    /// The drag's edit could not be made; `reason` is for a person to read.
    void refused(const QString& reason);

protected:
    /// Takes Esc, from anywhere in the application, while a drag goes on.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Drag {
        core::GumballDrag maths;
        std::vector<geometry::ObjectId> ids;
        float x;  ///< Where the press was, in the view's pixels.
        float y;
        /// Whether the cursor has left the press's drag distance: if not,
        /// the press is a click, which moves nothing.
        bool moved;
        std::optional<core::Transform> placement;  ///< The last transform the drag gave.
    };

    /// Shows the gumball at the selection's centre, or hides it.
    void place();
    void pressed(core::Handle handle, const PickRequest& request);
    void dragged(const PickRequest& request);
    void released(const PickRequest& request);
    /// Ends the drag and its preview, pushing nothing.
    void cancel();
    /// Ends the drag: the preview, the marker and the key filter.
    void end_drag();

    DocumentController* document_;  // Not owned; outlive the gumball.
    ViewportGrid* viewports_;
    CommandPanel* commands_;
    std::optional<core::Point3> centre_;
    std::optional<Drag> drag_;
    bool enabled_ = true;
    bool aside_ = false;
};

}  // namespace lilivy::ui
