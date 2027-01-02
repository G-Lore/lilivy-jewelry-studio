// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QOpenGLFunctions_4_5_Core>
#include <QOpenGLWidget>
#include <QPoint>
#include <QPointF>
#include <QString>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/gumball.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/selection.hpp"

class QAction;
class QEvent;
class QLabel;
class QMenu;
class QMouseEvent;
class QToolButton;
class QWheelEvent;

namespace lilivy::ui {

/// One object a viewport draws: its mesh shaded in one colour, and its edges
/// as lines over it.
///
/// The mesh and the edges are referred to, not copied: they are the model's
/// (`geometry::DisplayItem`), and need to last only until `set_scene`
/// returns. `id` and `revision` name the geometry (`geometry::Object`): an
/// item a view already holds under the same id and revision is not read
/// again, so every item a view is given must come from one model
/// (`Viewport::set_scene`).
struct SceneItem {
    geometry::ObjectId id;
    std::uint32_t revision;
    std::reference_wrapper<const core::Mesh> mesh;
    std::reference_wrapper<const core::Wireframe> edges;
    QColor colour;
};

/// The name of `view` for a person: "Top", "Perspective", translated.
[[nodiscard]] QString view_title(core::StandardView view);

/// A view of the scene, drawn with OpenGL 4.5 core (ADR012): each item's
/// triangles flat-shaded in its colour, and its edges as dark lines over
/// them; an item with no triangles, a curve, has its edges drawn in its
/// colour instead, all of it over the construction grid when that is shown
/// (`set_construction_grid`). A flat button in the corner (object name `view_title`)
/// names the view and opens its menu: Maximise, checked while the view
/// fills the grid, Zoom Extents and Reset Camera for this view alone, then
/// any action added with `add_title_action`. A press on the button is
/// never a click in the scene.
///
/// The mouse moves the camera. In the perspective view the middle button
/// orbits, and Shift with it pans; in the orthographic views the middle
/// button pans. The wheel zooms in every view. A double-click with the left
/// button emits `double_clicked`, unless it lands on a gumball handle,
/// where it begins a drag as a press would. A click with the left button, one the
/// mouse moves less than Qt's drag distance before its release, emits
/// `clicked`, with what picking needs: the view does not pick, since it
/// holds the scene only in GPU form. Qt sends the first click of a
/// double-click before the double-click itself, so it emits `clicked` too;
/// a double-click where the last click was then emits `click_withdrawn`,
/// for whoever acted on that click to take it back. A move with no button
/// held emits `hovered`, in the same terms as a click, and leaving the view
/// `hover_left`; `set_marker` shows where a click there would put a point.
/// While `set_clicks_only` is on, a double-click is a second click: neither
/// `click_withdrawn` nor `double_clicked`, and its release emits `clicked`.
///
/// The objects `set_highlighted` names are drawn highlighted: their faces
/// mixed with the highlight colour, their edges in it. The lines
/// `set_overlay` gives are drawn over them in a colour of their own.
/// `set_gumball` draws a manipulator over everything, whose handles a left
/// drag takes instead of a click; `set_preview` draws some objects placed
/// by a matrix, without reading them again.
///
/// The view keeps each object it draws under its id, in GPU form on the
/// CPU and, once painted, as OpenGL objects, until the object changes or
/// leaves the scene: a new scene costs only what changed in it.
///
/// The OpenGL objects live as long as the widget's context: they are made
/// when it is (`initializeGL`) and deleted when it goes, or with the widget.
/// The CPU form is what is uploaded again into a new context.
class Viewport final : public QOpenGLWidget {
    Q_OBJECT

public:
    explicit Viewport(core::StandardView view);
    ~Viewport() override;

    Viewport(const Viewport&) = delete;
    Viewport& operator=(const Viewport&) = delete;
    Viewport(Viewport&&) = delete;
    Viewport& operator=(Viewport&&) = delete;

    /// Makes `items` what the view draws, in their order, and keeps no
    /// reference to them past the call.
    ///
    /// Only an item whose id is new to the view, or whose revision differs
    /// from the one it holds, has its geometry read and converted (counted
    /// by `reads`); one it holds takes its new colour alone, and an id no
    /// longer in `items` is let go, so one that comes back (a hidden layer
    /// shown again) is read again. An item whose mesh breaks a `core::Mesh`
    /// guarantee (an index out of range), or is too large to draw, is left
    /// out, with a warning, and is read and warned about again at every call
    /// until it is fixed. The camera stays where it is, but its clip planes
    /// take in the new scene (`core::Camera::hold`).
    ///
    /// The ids name objects of one model for the life of the view: ids and
    /// revisions both start at 0 in every model, so a view given another
    /// model's scene would keep drawing the old geometry under a matching
    /// id. Showing another document needs a new view, or a cleared scene
    /// (`set_scene({})`) between the two.
    void set_scene(std::span<const SceneItem> items);

    /// How many times `set_scene` has read an item's geometry into GPU form
    /// since the view was made: once for each item new to it or changed.
    /// It counts the reading of the model, not the uploads to the GPU,
    /// which a new context repeats from what the view already holds.
    [[nodiscard]] std::uint64_t reads() const noexcept { return reads_; }

    /// How many objects the view holds: those of the last scene it drew.
    [[nodiscard]] std::size_t item_count() const noexcept { return order_.size(); }

    /// Draws the objects `ids` names highlighted, and every other one not;
    /// an id the scene does not hold is kept, for when it does. Nothing is
    /// read or uploaded again: only the colours of the next paint change.
    void set_highlighted(std::span<const geometry::ObjectId> ids);

    /// Whether `id` is drawn highlighted when the scene holds it.
    [[nodiscard]] bool highlighted(geometry::ObjectId id) const noexcept {
        return highlighted_.contains(id);
    }

    /// Draws `lines` over the scene in the pick colour, apart from what it
    /// highlights: what a running command has picked, such as the edges a
    /// fillet is to round. The lines are copied; an empty span draws none.
    /// They do not count as the scene: `zoom_extents` leaves them out. An
    /// overlay too large to draw in one call draws nothing, with a warning.
    void set_overlay(std::span<const core::Polyline> lines);

    /// How many lines the overlay draws: those of two points or more.
    [[nodiscard]] std::size_t overlay_lines() const noexcept { return overlay_lines_; }

    /// Marks `point` with a small square (object name `snap_marker`) and
    /// `text` beside it (`snap_label`, left out when `text` is empty): where
    /// a click would put a point, and what it would snap to. No point, or
    /// one the view does not show (behind the eye), takes the marker away.
    /// The marker is placed when it is set; a move of the camera, a fit
    /// or a new size takes it away, until the next `hovered` sets it again.
    void set_marker(const std::optional<core::Point3>& point, const QString& text);

    /// Whether a double-click is a second click rather than a double-click
    /// (off at first): what a command placing one thing per click wants.
    void set_clicks_only(bool on) noexcept { clicks_only_ = on; }
    [[nodiscard]] bool clicks_only() const noexcept { return clicks_only_; }

    /// Draws a gumball at `centre` (`core::gumball_lines`, the same size in
    /// pixels at any zoom), over everything else; no centre takes it away.
    /// The handle under the cursor is drawn highlighted, and so is the one
    /// a drag holds. A left press on a handle begins a drag of it, which
    /// the view reports (`gumball_pressed`, `gumball_dragged`,
    /// `gumball_released`) rather than as a click; what the drag does is
    /// up to whoever listens.
    void set_gumball(const std::optional<core::Point3>& centre);

    /// Where the gumball is drawn, if it is.
    [[nodiscard]] const std::optional<core::Point3>& gumball() const noexcept { return gumball_; }

    /// The lines of the gumball as the view draws it now; none without one.
    [[nodiscard]] std::vector<core::GumballLine> gumball_lines();

    /// The handle drawn highlighted: the one a drag holds, else the one
    /// under the cursor.
    [[nodiscard]] std::optional<core::Handle> hovered_handle() const noexcept {
        return hovered_handle_;
    }

    /// Ends the gumball drag going on, if one is, without its release: the
    /// rest of it, to the release, does nothing (Esc cancels a drag). If
    /// the release goes elsewhere (to a modal dialog opened meanwhile), the
    /// next move with the left button up, or the next left press, ends the
    /// wait for it: the view picks and hovers again.
    void end_gumball_drag() noexcept;

    /// Draws the objects `ids` names placed by `placement` (a model matrix,
    /// such as `core::Transform::to_matrix`), and every other one where it
    /// is: the preview of a drag. Nothing is read or uploaded again.
    void set_preview(std::span<const geometry::ObjectId> ids, const core::Mat4& placement);

    /// Draws every object where it is again.
    void clear_preview();

    /// Whether `id` is drawn placed by a preview.
    [[nodiscard]] bool previewed(geometry::ObjectId id) const noexcept {
        return previewed_.contains(id);
    }

    /// Draws the construction grid on the view's construction plane
    /// (`core::grid_lines` on `core::plane_for`), or not: under everything
    /// else, never hiding what is behind it, however far the plane lies
    /// from what the clip planes hold, its minor lines left out while
    /// a millimetre is under `kMinorGridPixels` pixels at the camera's
    /// target. The grid is no part of the scene: `zoom_extents` leaves it
    /// out. Off until set.
    void set_construction_grid(bool shown);

    /// Whether the construction grid is drawn.
    [[nodiscard]] bool construction_grid() const noexcept { return construction_grid_; }

    /// Below this many pixels to a millimetre, the grid's minor lines are
    /// left out: they would merge into a wash.
    static constexpr float kMinorGridPixels = 4.0F;

    /// Whether the grid's minor lines are drawn at the current zoom and
    /// size, when the grid is.
    [[nodiscard]] bool minor_grid_shown() const noexcept;

    /// Fits the camera to the whole scene, at the next paint or click,
    /// when the view's size is known. An empty scene keeps the camera where
    /// it is.
    void zoom_extents();

    /// Puts the camera back where it starts (`core::Camera::standard`), its
    /// clip planes holding the scene.
    void reset_camera();

    /// Checks the title menu's Maximise, or not: whether the view fills
    /// the grid. Emits nothing.
    void show_maximised(bool maximised);

    /// Adds `action` to the end of the title menu, after a separator before
    /// the first one added. The action is not taken over: one action may
    /// serve every view.
    void add_title_action(QAction& action);

    /// The title button, a child of the view.
    [[nodiscard]] QToolButton& title_button() const noexcept { return *title_; }

    [[nodiscard]] core::StandardView view() const noexcept { return view_; }
    [[nodiscard]] const core::Camera& camera() const noexcept { return camera_; }

    /// The camera the view is seen through at its next paint: `camera`, or
    /// the fit `zoom_extents` asked for, which a view that is hidden has
    /// still to make.
    [[nodiscard]] core::Camera camera_shown() const noexcept;

    /// Whether the view got an OpenGL 4.5 core context and built its
    /// shaders. Until it is first shown it has not tried. Without them it
    /// draws only its background, and its title says which is missing, in
    /// the danger colour; if
    /// Qt could make no context at all, the view is never asked to draw.
    [[nodiscard]] bool renders() const noexcept { return renders_; }

Q_SIGNALS:
    void double_clicked();

    /// The title menu's Maximise was chosen: `maximised` is its new check.
    void maximise_toggled(bool maximised);

    /// A click with the left button, as `request` describes it, with the
    /// keyboard `modifiers` held at its release.
    void clicked(const lilivy::ui::PickRequest& request, Qt::KeyboardModifiers modifiers);

    /// The last `clicked` was the first click of a double-click.
    void click_withdrawn();

    /// The mouse moved over the view with no button held, to where
    /// `request` describes: for a command that waits for a point to show
    /// where a click would put it.
    void hovered(const lilivy::ui::PickRequest& request);

    /// The mouse left the view.
    void hover_left();

    /// The left button went down on `handle` of the gumball, where
    /// `request` describes.
    void gumball_pressed(lilivy::core::Handle handle, const lilivy::ui::PickRequest& request);

    /// The mouse moved, in a gumball drag, to where `request` describes.
    void gumball_dragged(const lilivy::ui::PickRequest& request);

    /// The left button came up, ending a gumball drag, where `request`
    /// describes.
    void gumball_released(const lilivy::ui::PickRequest& request);

protected:
    void initializeGL() override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;
    /// Takes the pointer entering the title button for leaving the view:
    /// Qt sends a widget no Leave when the pointer enters its own child.
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    /// An object's geometry in the form the GPU takes it: the mesh's
    /// positions, then the edges' points, in one array.
    struct Prepared {
        std::vector<float> positions;  // x, y, z per position
        std::vector<std::uint32_t> triangles;
        /// Line strips, one per drawn edge, apart by the restart index.
        std::vector<std::uint32_t> edges;
        std::optional<core::Aabb> bounds;
    };

    /// The OpenGL objects of one object.
    struct Uploaded {
        GLuint vertex_array = 0;
        GLuint position_buffer = 0;
        GLuint triangle_buffer = 0;
        GLuint edge_buffer = 0;
        GLsizei triangle_indices = 0;
        GLsizei edge_indices = 0;
    };

    /// What the view holds of one object.
    struct Item {
        std::uint32_t revision = 0;
        Prepared prepared;
        std::array<float, 3> colour{};
        /// Made at the first paint that finds it missing.
        std::optional<Uploaded> uploaded;
    };

    enum class Drag : std::uint8_t { None, Orbit, Pan };

    /// Where a gumball drag is: none, going on, or ended early and waiting
    /// for its release.
    enum class GumballDrag : std::uint8_t { None, Dragging, Ended };

    /// `item`'s geometry in GPU form, or none if it cannot be drawn.
    [[nodiscard]] static std::optional<Prepared> prepare(const SceneItem& item);
    /// Makes the OpenGL objects of `prepared`; needs the context current.
    [[nodiscard]] static Uploaded upload(QOpenGLFunctions_4_5_Core& gl, const Prepared& prepared);
    /// Deletes the OpenGL objects of `uploaded`; needs the context current.
    static void release(QOpenGLFunctions_4_5_Core& gl, const Uploaded& uploaded);

    [[nodiscard]] float aspect() const noexcept;
    /// Fits the camera, if `zoom_extents` asked for it, to the current size.
    void apply_pending_fit() noexcept;
    /// What a click at `position`, in the widget's pixels, picks along.
    [[nodiscard]] PickRequest pick_request(QPointF position) noexcept;
    /// Draws round each curve whose colour is lost on the background, which
    /// `place` has the edge program put where it is drawn; needs the context
    /// current, that program in use and the restart index on.
    void paint_outlines(QOpenGLFunctions_4_5_Core& gl,
                        const std::function<void(geometry::ObjectId)>& place);
    /// Draws the gumball over everything; needs the context current.
    void paint_gumball(QOpenGLFunctions_4_5_Core& gl, const core::Mat4& view);
    /// Makes the grid's OpenGL objects; needs the context current.
    void upload_grid(QOpenGLFunctions_4_5_Core& gl);
    /// Draws the grid, if shown, under everything to come; needs the
    /// context current and the edge program's matrices set.
    void paint_grid(QOpenGLFunctions_4_5_Core& gl);
    /// Highlights the handle under the cursor at `request`, if any.
    void hover_handle(const PickRequest& request);
    /// Begins a drag of the gumball handle a left press `event` is on, and
    /// says whether it was on one.
    bool press_gumball(QMouseEvent* event);
    /// Stops waiting for the release of a drag ended early once the left
    /// button is not `held`: its release went to another window.
    void forget_lost_release(Qt::MouseButtons held) noexcept;
    void upload_missing(QOpenGLFunctions_4_5_Core& gl);
    void release_retired(QOpenGLFunctions_4_5_Core& gl);
    void release_gl();

    core::StandardView view_;
    core::Camera camera_;
    QToolButton* title_;         // Owned by this widget, as its child.
    QMenu* title_menu_;          // Owned by the title button.
    QAction* maximise_;          // Owned by the menu.
    bool title_extras_ = false;  // Whether add_title_action has added one.
    // The snap marker and its label, children of this widget too.
    QLabel* marker_;
    QLabel* marker_label_;

    std::map<geometry::ObjectId, Item> items_;
    std::vector<geometry::ObjectId> order_;  // The ids of items_, in scene order.
    /// OpenGL objects of items that left the scene or changed, to delete at
    /// the next paint, when the context is current.
    std::vector<Uploaded> retired_;
    std::optional<core::Aabb> scene_bounds_;
    std::set<geometry::ObjectId> highlighted_;
    /// The overlay's lines in GPU form (positions and strips only), and
    /// their OpenGL objects once painted.
    Prepared overlay_;
    std::optional<Uploaded> overlay_uploaded_;
    std::size_t overlay_lines_ = 0;
    std::uint64_t reads_ = 0;
    bool fit_pending_ = false;

    std::optional<core::Point3> gumball_;
    std::optional<core::Handle> hovered_handle_;
    GumballDrag gumball_drag_ = GumballDrag::None;
    /// The objects a preview places, and the model matrix it places them by.
    std::set<geometry::ObjectId> previewed_;
    core::Mat4 preview_ = core::Mat4::identity();
    /// The gumball's OpenGL objects, made with the programs; its points
    /// are uploaded again at every paint.
    GLuint gumball_array_ = 0;
    GLuint gumball_buffer_ = 0;
    /// The construction grid: whether it is drawn, and its OpenGL objects,
    /// made with the programs. Its points, two per line, are grouped by
    /// kind (`core::GridLineKind` order); `grid_points_` counts each kind's.
    bool construction_grid_ = false;
    GLuint grid_array_ = 0;
    GLuint grid_buffer_ = 0;
    std::array<GLsizei, 4> grid_points_{};

    /// The context's OpenGL 4.5 functions, made with each context and let go
    /// with it: Qt counts references to a context's function tables, so one
    /// kept past its context keeps them alive.
    std::optional<QOpenGLFunctions_4_5_Core> gl_;
    bool renders_ = false;
    GLuint shaded_program_ = 0;
    GLuint edge_program_ = 0;

    Drag drag_ = Drag::None;
    QPoint last_position_;
    /// Where the left button went down, while it is down.
    std::optional<QPoint> left_pressed_at_;
    /// Where the last click emitted was, until a double-click.
    std::optional<QPoint> last_click_at_;
    bool clicks_only_ = false;
};

}  // namespace lilivy::ui
