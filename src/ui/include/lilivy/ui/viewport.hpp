// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QOpenGLFunctions_4_5_Core>
#include <QOpenGLWidget>
#include <QPoint>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mesh.hpp"

class QLabel;
class QMouseEvent;
class QWheelEvent;

namespace lilivy::ui {

/// One thing a viewport draws: a mesh, shaded in one colour.
struct SceneItem {
    core::Mesh mesh;
    QColor colour;
};

/// A view of the scene, drawn with OpenGL 4.5 core (ADR012): each item's
/// triangles flat-shaded in its colour, and the borders of its faces
/// (`core::boundary_edges`) as dark lines over them. A label in the corner
/// names the view.
///
/// The mouse moves the camera. In the perspective view the middle button
/// orbits, and Shift with it pans; in the orthographic views the middle
/// button pans. The wheel zooms in every view. A double-click with the left
/// button emits `double_clicked`.
///
/// The OpenGL objects live as long as the widget's context: they are made
/// when it is (`initializeGL`) and deleted when it goes, or with the widget.
/// The scene is also kept on the CPU, already in GPU form, to be uploaded
/// again into a new context.
class Viewport final : public QOpenGLWidget {
    Q_OBJECT

public:
    explicit Viewport(core::StandardView view);
    ~Viewport() override;

    Viewport(const Viewport&) = delete;
    Viewport& operator=(const Viewport&) = delete;
    Viewport(Viewport&&) = delete;
    Viewport& operator=(Viewport&&) = delete;

    /// Replaces what the view draws with `items`, which it copies. An item
    /// whose mesh breaks a `core::Mesh` guarantee (an index out of range) is
    /// left out, with a warning. The camera stays where it is, but its
    /// clip planes take in the new scene (`core::Camera::hold`).
    void set_scene(std::span<const SceneItem> items);

    /// Fits the camera to the whole scene, at the next paint, when the
    /// view's size is known. An empty scene keeps the camera where it is.
    void zoom_extents();

    [[nodiscard]] core::StandardView view() const noexcept { return view_; }
    [[nodiscard]] const core::Camera& camera() const noexcept { return camera_; }

    /// Whether the view got an OpenGL 4.5 core context and built its
    /// shaders. Until it is first shown it has not tried. Without them it
    /// draws only its background, and its label says which is missing; if
    /// Qt could make no context at all, the view is never asked to draw.
    [[nodiscard]] bool renders() const noexcept { return renders_; }

Q_SIGNALS:
    void double_clicked();

protected:
    void initializeGL() override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    /// An item in the form the GPU takes it.
    struct Prepared {
        std::vector<float> positions;  // x, y, z per position
        std::vector<std::uint32_t> triangles;
        std::vector<std::uint32_t> edges;
        std::array<float, 3> colour{};
    };

    /// The OpenGL objects of one item.
    struct Uploaded {
        GLuint vertex_array = 0;
        GLuint position_buffer = 0;
        GLuint triangle_buffer = 0;
        GLuint edge_buffer = 0;
        GLsizei triangle_indices = 0;
        GLsizei edge_indices = 0;
        std::array<float, 3> colour{};
    };

    enum class Drag : std::uint8_t { None, Orbit, Pan };

    [[nodiscard]] float aspect() const noexcept;
    void upload(QOpenGLFunctions_4_5_Core& gl);
    void release_items(QOpenGLFunctions_4_5_Core& gl);
    void release_gl();

    core::StandardView view_;
    core::Camera camera_;
    QLabel* label_;  // Owned by this widget, as its child.

    std::vector<Prepared> scene_;
    std::optional<core::Aabb> scene_bounds_;
    bool scene_changed_ = false;
    bool fit_pending_ = false;

    /// The context's OpenGL 4.5 functions, made with each context and let go
    /// with it: Qt counts references to a context's function tables, so one
    /// kept past its context keeps them alive.
    std::optional<QOpenGLFunctions_4_5_Core> gl_;
    bool renders_ = false;
    GLuint shaded_program_ = 0;
    GLuint edge_program_ = 0;
    std::vector<Uploaded> uploaded_;

    Drag drag_ = Drag::None;
    QPoint last_position_;
};

}  // namespace lilivy::ui
