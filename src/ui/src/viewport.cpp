// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/viewport.hpp"

#include <QByteArray>
#include <QFile>
#include <QLabel>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QString>
#include <QSurfaceFormat>
#include <QWheelEvent>
#include <QtLogging>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The OpenGL the viewport asks for (ADR012), and its depth buffer's bits.
constexpr int kGlMajorVersion = 4;
constexpr int kGlMinorVersion = 5;
constexpr int kDepthBits = 24;

constexpr std::array<float, 3> kClearColour{0.19F, 0.20F, 0.22F};
constexpr std::array<float, 3> kEdgeColour{0.06F, 0.06F, 0.07F};

/// The uniform locations the shaders fix (`layout(location = ...)`).
constexpr GLint kModelViewLocation = 0;
constexpr GLint kProjectionLocation = 1;
constexpr GLint kColourLocation = 2;
/// The vertex attribute and buffer binding of the positions.
constexpr GLuint kPositionAttribute = 0;
constexpr GLuint kPositionBinding = 0;

/// Orbit turns the camera this far per pixel dragged, in radians.
constexpr float kOrbitPerPixel = 0.01F;
/// One wheel step (Qt's 120 units, one notch of most mice) zooms this much.
constexpr float kZoomPerStep = 1.2F;
constexpr float kWheelUnitsPerStep = 120.0F;

/// Where the view's name sits, from the top-left corner, in pixels.
constexpr int kLabelMargin = 6;

QString view_title(core::StandardView view) {
    switch (view) {
        case core::StandardView::Top:
            return Viewport::tr("Top");
        case core::StandardView::Front:
            return Viewport::tr("Front");
        case core::StandardView::Right:
            return Viewport::tr("Right");
        case core::StandardView::Perspective:
            return Viewport::tr("Perspective");
    }
    return {};
}

template <typename T>
GLsizeiptr byte_size(const std::vector<T>& values) noexcept {
    return static_cast<GLsizeiptr>(values.size() * sizeof(T));
}

/// Compiles the shader stage `stage` from the resource `path`, or reports
/// why it could not and gives no shader.
std::optional<GLuint> compile(QOpenGLFunctions_4_5_Core& gl, GLenum stage, const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("Viewport: cannot read the shader %s", qUtf8Printable(path));
        return std::nullopt;
    }
    const QByteArray source = file.readAll();
    const char* text = source.constData();
    const auto length = static_cast<GLint>(source.size());

    const GLuint shader = gl.glCreateShader(stage);
    gl.glShaderSource(shader, 1, &text, &length);
    gl.glCompileShader(shader);
    GLint compiled = GL_FALSE;
    gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
        GLint log_length = 0;
        gl.glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &log_length);
        QByteArray log(std::max(log_length, 1), '\0');
        gl.glGetShaderInfoLog(shader, log_length, nullptr, log.data());
        qWarning("Viewport: the shader %s does not compile: %s", qUtf8Printable(path),
                 log.constData());
        gl.glDeleteShader(shader);
        return std::nullopt;
    }
    return shader;
}

/// Links a program from the vertex and fragment shader resources, or gives
/// no program (0) and reports why.
GLuint link(QOpenGLFunctions_4_5_Core& gl, const QString& vertex_path,
            const QString& fragment_path) {
    const std::optional<GLuint> vertex = compile(gl, GL_VERTEX_SHADER, vertex_path);
    const std::optional<GLuint> fragment = compile(gl, GL_FRAGMENT_SHADER, fragment_path);
    GLuint program = 0;
    if (vertex && fragment) {
        program = gl.glCreateProgram();
        gl.glAttachShader(program, *vertex);
        gl.glAttachShader(program, *fragment);
        gl.glLinkProgram(program);
        GLint linked = GL_FALSE;
        gl.glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked == GL_FALSE) {
            GLint log_length = 0;
            gl.glGetProgramiv(program, GL_INFO_LOG_LENGTH, &log_length);
            QByteArray log(std::max(log_length, 1), '\0');
            gl.glGetProgramInfoLog(program, log_length, nullptr, log.data());
            qWarning("Viewport: the shaders %s and %s do not link: %s", qUtf8Printable(vertex_path),
                     qUtf8Printable(fragment_path), log.constData());
            gl.glDeleteProgram(program);
            program = 0;
        }
    }
    // A shader attached to a program lives until the program goes.
    if (vertex) {
        gl.glDeleteShader(*vertex);
    }
    if (fragment) {
        gl.glDeleteShader(*fragment);
    }
    return program;
}

/// Whether every index of `mesh` names one of its positions, and its counts
/// fit what OpenGL draws in one call.
bool drawable(const core::Mesh& mesh) noexcept {
    constexpr auto kMaxIndices = static_cast<std::size_t>(std::numeric_limits<GLsizei>::max());
    // Up to six edge indices per triangle, when no triangle shares an edge.
    constexpr std::size_t kMaxEdgeIndicesPerTriangle = 6;
    if (mesh.positions.size() > std::numeric_limits<std::uint32_t>::max() ||
        mesh.triangles.size() > kMaxIndices / kMaxEdgeIndicesPerTriangle) {
        return false;
    }
    const auto count = static_cast<std::uint32_t>(mesh.positions.size());
    return std::ranges::all_of(mesh.triangles, [count](const auto& triangle) {
        return std::ranges::all_of(triangle,
                                   [count](std::uint32_t index) { return index < count; });
    });
}

/// The union of two boxes.
core::Aabb merged(const core::Aabb& lhs, const core::Aabb& rhs) noexcept {
    return {.min = {.x = std::min(lhs.min.x, rhs.min.x),
                    .y = std::min(lhs.min.y, rhs.min.y),
                    .z = std::min(lhs.min.z, rhs.min.z)},
            .max = {.x = std::max(lhs.max.x, rhs.max.x),
                    .y = std::max(lhs.max.y, rhs.max.y),
                    .z = std::max(lhs.max.z, rhs.max.z)}};
}

}  // namespace

Viewport::Viewport(core::StandardView view)
    : view_{view},
      camera_{core::Camera::standard(view)},
      label_{&make_child<QLabel>(*this, view_title(view))} {
    QSurfaceFormat format;
    format.setVersion(kGlMajorVersion, kGlMinorVersion);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(kDepthBits);
    setFormat(format);

    label_->setAttribute(Qt::WA_TransparentForMouseEvents);
    label_->setStyleSheet(u"color: #d8d8d8;"_s);
    label_->move(kLabelMargin, kLabelMargin);
}

Viewport::~Viewport() { release_gl(); }

void Viewport::set_scene(std::span<const SceneItem> items) {
    scene_.clear();
    scene_bounds_.reset();
    for (const SceneItem& item : items) {
        if (!drawable(item.mesh)) {
            qWarning("Viewport: a mesh with an index out of range is not drawn");
            continue;
        }
        Prepared prepared;
        prepared.positions.reserve(item.mesh.positions.size() * 3);
        for (const core::Point3& point : item.mesh.positions) {
            prepared.positions.push_back(static_cast<float>(point.x));
            prepared.positions.push_back(static_cast<float>(point.y));
            prepared.positions.push_back(static_cast<float>(point.z));
        }
        prepared.triangles.reserve(item.mesh.triangles.size() * 3);
        for (const auto& triangle : item.mesh.triangles) {
            prepared.triangles.insert(prepared.triangles.end(), triangle.begin(), triangle.end());
        }
        for (const core::MeshEdge& edge : core::boundary_edges(item.mesh)) {
            prepared.edges.insert(prepared.edges.end(), edge.begin(), edge.end());
        }
        prepared.colour = {item.colour.redF(), item.colour.greenF(), item.colour.blueF()};
        scene_.push_back(std::move(prepared));

        if (const std::optional<core::Aabb> box = core::bounds(item.mesh)) {
            scene_bounds_ = scene_bounds_ ? merged(*scene_bounds_, *box) : *box;
        }
    }
    // A scene of another size must not be clipped before the next fit.
    if (scene_bounds_) {
        camera_.hold(*scene_bounds_);
    }
    scene_changed_ = true;
    update();
}

void Viewport::zoom_extents() {
    fit_pending_ = true;
    update();
}

float Viewport::aspect() const noexcept {
    return height() > 0 ? static_cast<float>(width()) / static_cast<float>(height()) : 1.0F;
}

void Viewport::initializeGL() {
    // A new context: whatever the old one held went with it (release_gl).
    renders_ = false;
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Viewport::release_gl,
            Qt::DirectConnection);
    QString title = view_title(view_);
    QOpenGLFunctions_4_5_Core& gl = gl_.emplace();
    if (gl.initializeOpenGLFunctions()) {
        shaded_program_ =
            link(gl, u":/lilivy/shaders/mesh.vert"_s, u":/lilivy/shaders/shaded.frag"_s);
        edge_program_ = link(gl, u":/lilivy/shaders/mesh.vert"_s, u":/lilivy/shaders/edge.frag"_s);
        renders_ = shaded_program_ != 0 && edge_program_ != 0;
        if (!renders_) {
            title = tr("%1 (the shaders failed; see the log)").arg(title);
        }
    } else {
        qWarning("Viewport: OpenGL %d.%d is not 4.5 core; the view draws nothing",
                 context()->format().majorVersion(), context()->format().minorVersion());
        gl_.reset();
        title = tr("%1 (needs OpenGL 4.5)").arg(title);
    }
    label_->setText(title);
    label_->adjustSize();
    scene_changed_ = true;
}

void Viewport::paintGL() {
    if (!renders_ || !gl_.has_value()) {
        // Plain background, through OpenGL 1.0 calls that any context has:
        // a framebuffer nobody clears holds whatever the driver left there.
        QOpenGLFunctions& basic = *context()->functions();
        basic.glClearColor(kClearColour.at(0), kClearColour.at(1), kClearColour.at(2), 1.0F);
        basic.glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    QOpenGLFunctions_4_5_Core& gl = *gl_;
    if (scene_changed_) {
        upload(gl);
        scene_changed_ = false;
    }
    if (fit_pending_) {
        if (scene_bounds_) {
            camera_.fit(*scene_bounds_, aspect());
        }
        fit_pending_ = false;
    }

    gl.glClearColor(kClearColour.at(0), kClearColour.at(1), kClearColour.at(2), 1.0F);
    gl.glClear(GL_COLOR_BUFFER_BIT);
    gl.glClear(GL_DEPTH_BUFFER_BIT);
    gl.glEnable(GL_DEPTH_TEST);
    gl.glDepthFunc(GL_LEQUAL);

    const core::Mat4 model_view = camera_.view();
    const core::Mat4 projection = camera_.projection(aspect());
    for (const GLuint program : {shaded_program_, edge_program_}) {
        gl.glProgramUniformMatrix4fv(program, kModelViewLocation, 1, GL_FALSE,
                                     model_view.elements().data());
        gl.glProgramUniformMatrix4fv(program, kProjectionLocation, 1, GL_FALSE,
                                     projection.elements().data());
    }

    // The faces, pushed back a little so that their borders, drawn at the
    // same depth after them, win the depth test.
    gl.glUseProgram(shaded_program_);
    gl.glEnable(GL_POLYGON_OFFSET_FILL);
    gl.glPolygonOffset(1.0F, 1.0F);
    for (const Uploaded& item : uploaded_) {
        if (item.triangle_indices > 0) {
            gl.glProgramUniform3fv(shaded_program_, kColourLocation, 1, item.colour.data());
            gl.glVertexArrayElementBuffer(item.vertex_array, item.triangle_buffer);
            gl.glBindVertexArray(item.vertex_array);
            gl.glDrawElements(GL_TRIANGLES, item.triangle_indices, GL_UNSIGNED_INT, nullptr);
        }
    }
    gl.glDisable(GL_POLYGON_OFFSET_FILL);

    gl.glUseProgram(edge_program_);
    gl.glProgramUniform3fv(edge_program_, kColourLocation, 1, kEdgeColour.data());
    for (const Uploaded& item : uploaded_) {
        if (item.edge_indices > 0) {
            gl.glVertexArrayElementBuffer(item.vertex_array, item.edge_buffer);
            gl.glBindVertexArray(item.vertex_array);
            gl.glDrawElements(GL_LINES, item.edge_indices, GL_UNSIGNED_INT, nullptr);
        }
    }
    gl.glBindVertexArray(0);
    gl.glUseProgram(0);
}

void Viewport::upload(QOpenGLFunctions_4_5_Core& gl) {
    release_items(gl);
    uploaded_.reserve(scene_.size());
    for (const Prepared& item : scene_) {
        Uploaded uploaded;
        uploaded.colour = item.colour;
        gl.glCreateVertexArrays(1, &uploaded.vertex_array);
        gl.glCreateBuffers(1, &uploaded.position_buffer);
        gl.glCreateBuffers(1, &uploaded.triangle_buffer);
        gl.glCreateBuffers(1, &uploaded.edge_buffer);
        // set_scene kept only meshes whose index counts, triangles and edges
        // both, fit a GLsizei.
        uploaded.triangle_indices = static_cast<GLsizei>(item.triangles.size());
        uploaded.edge_indices = static_cast<GLsizei>(item.edges.size());
        uploaded_.push_back(uploaded);

        gl.glNamedBufferData(uploaded.position_buffer, byte_size(item.positions),
                             item.positions.data(), GL_STATIC_DRAW);
        gl.glNamedBufferData(uploaded.triangle_buffer, byte_size(item.triangles),
                             item.triangles.data(), GL_STATIC_DRAW);
        gl.glNamedBufferData(uploaded.edge_buffer, byte_size(item.edges), item.edges.data(),
                             GL_STATIC_DRAW);

        gl.glVertexArrayVertexBuffer(uploaded.vertex_array, kPositionBinding,
                                     uploaded.position_buffer, 0, 3 * sizeof(float));
        gl.glEnableVertexArrayAttrib(uploaded.vertex_array, kPositionAttribute);
        gl.glVertexArrayAttribFormat(uploaded.vertex_array, kPositionAttribute, 3, GL_FLOAT,
                                     GL_FALSE, 0);
        gl.glVertexArrayAttribBinding(uploaded.vertex_array, kPositionAttribute, kPositionBinding);
    }
}

// Needs the context current.
void Viewport::release_items(QOpenGLFunctions_4_5_Core& gl) {
    for (const Uploaded& item : uploaded_) {
        gl.glDeleteVertexArrays(1, &item.vertex_array);
        gl.glDeleteBuffers(1, &item.position_buffer);
        gl.glDeleteBuffers(1, &item.triangle_buffer);
        gl.glDeleteBuffers(1, &item.edge_buffer);
    }
    uploaded_.clear();
}

// Called with the widget, or by the context about to go; either way the
// context still exists, and is made current for the deletes.
//
// It always lets go of the context first, even when there is nothing to
// delete (initializeGL found no 4.5 core and made nothing): the base class
// destructor deletes the context after this class is gone, and a connection
// left in place would call this function on the destroyed view.
void Viewport::release_gl() {
    if (context() != nullptr) {
        disconnect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Viewport::release_gl);
    }
    renders_ = false;
    // Programs and uploads exist only while the functions do.
    if (!gl_.has_value()) {
        return;
    }
    QOpenGLFunctions_4_5_Core& gl = *gl_;
    if (shaded_program_ == 0 && edge_program_ == 0 && uploaded_.empty()) {
        gl_.reset();
        return;
    }
    makeCurrent();
    release_items(gl);
    gl.glDeleteProgram(shaded_program_);
    gl.glDeleteProgram(edge_program_);
    shaded_program_ = 0;
    edge_program_ = 0;
    gl_.reset();
    doneCurrent();
}

void Viewport::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::MiddleButton) {
        QOpenGLWidget::mousePressEvent(event);
        return;
    }
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    drag_ = camera_.is_perspective() && !shift ? Drag::Orbit : Drag::Pan;
    last_position_ = event->position().toPoint();
    event->accept();
}

void Viewport::mouseMoveEvent(QMouseEvent* event) {
    if (drag_ == Drag::None) {
        QOpenGLWidget::mouseMoveEvent(event);
        return;
    }
    const QPoint position = event->position().toPoint();
    const QPoint delta = position - last_position_;
    last_position_ = position;
    const auto dx = static_cast<float>(delta.x());
    const auto dy = static_cast<float>(delta.y());
    switch (drag_) {
        case Drag::Orbit:
            // Dragging right turns the model's front to the right; dragging
            // down tips its top toward the eye.
            camera_.orbit(-dx * kOrbitPerPixel, -dy * kOrbitPerPixel);
            break;
        case Drag::Pan:
            if (height() > 0) {
                // Pixels to device units of a square view; Qt's y grows down.
                const auto scale = 2.0F / static_cast<float>(height());
                camera_.pan(dx * scale, -dy * scale);
            }
            break;
        case Drag::None:
            break;
    }
    event->accept();
    update();
}

void Viewport::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton && drag_ != Drag::None) {
        drag_ = Drag::None;
        event->accept();
        return;
    }
    QOpenGLWidget::mouseReleaseEvent(event);
}

void Viewport::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QOpenGLWidget::mouseDoubleClickEvent(event);
        return;
    }
    event->accept();
    Q_EMIT double_clicked();
}

void Viewport::wheelEvent(QWheelEvent* event) {
    const auto steps = static_cast<float>(event->angleDelta().y()) / kWheelUnitsPerStep;
    if (steps == 0.0F) {
        QOpenGLWidget::wheelEvent(event);
        return;
    }
    camera_.zoom(std::pow(kZoomPerStep, steps));
    event->accept();
    update();
}

}  // namespace lilivy::ui
