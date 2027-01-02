// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/viewport.hpp"

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QEvent>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPoint>
#include <QPointF>
#include <QResizeEvent>
#include <QString>
#include <QStyle>
#include <QSurfaceFormat>
#include <QToolButton>
#include <QWheelEvent>
#include <QtLogging>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/gumball.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/theme.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The OpenGL the viewport asks for (ADR012), and its depth buffer's bits.
constexpr int kGlMajorVersion = 4;
constexpr int kGlMinorVersion = 5;
constexpr int kDepthBits = 24;

/// A theme token as OpenGL takes a colour: each channel from 0 to 1, with
/// no colour management (none exists in the application).
std::array<float, 3> gl_colour(Token token) noexcept {
    constexpr float kChannelMax = 255.0F;
    const core::Rgb rgb = colour(token);
    return {static_cast<float>(rgb.red) / kChannelMax, static_cast<float>(rgb.green) / kChannelMax,
            static_cast<float>(rgb.blue) / kChannelMax};
}

/// The uniform locations the shaders fix (`layout(location = ...)`).
constexpr GLint kModelViewLocation = 0;
constexpr GLint kProjectionLocation = 1;
constexpr GLint kColourLocation = 2;
constexpr GLint kShiftLocation = 3;

/// The contrast with the background under which a curve is outlined. It is
/// less than what a mark is held to (3:1), since the colour is the layer's
/// and an outline around it changes how it looks: at 2:1 the curves that are
/// lost get one, and no standard layer's on the dark themes does.
constexpr double kLostCurve = 2.0;

/// The eight pixels round one: where a curve's outline is drawn.
constexpr std::array<std::array<float, 2>, 8> kAround{{{-1.0F, -1.0F},
                                                       {0.0F, -1.0F},
                                                       {1.0F, -1.0F},
                                                       {-1.0F, 0.0F},
                                                       {1.0F, 0.0F},
                                                       {-1.0F, 1.0F},
                                                       {0.0F, 1.0F},
                                                       {1.0F, 1.0F}}};

/// `colour`, as OpenGL takes it, in 8 bits a channel.
core::Rgb rgb_of(const std::array<float, 3>& colour) noexcept {
    constexpr float kChannelMax = 255.0F;
    const auto channel = [](float value) {
        return static_cast<std::uint8_t>(std::lround(value * kChannelMax));
    };
    return {.red = channel(colour.at(0)),
            .green = channel(colour.at(1)),
            .blue = channel(colour.at(2))};
}
/// The vertex attribute and buffer binding of the positions.
constexpr GLuint kPositionAttribute = 0;
constexpr GLuint kPositionBinding = 0;

/// Orbit turns the camera this far per pixel dragged, in radians.
constexpr float kOrbitPerPixel = 0.01F;
/// One wheel step (Qt's 120 units, one notch of most mice) zooms this much.
constexpr float kZoomPerStep = 1.2F;
constexpr float kWheelUnitsPerStep = 120.0F;

/// Where the view's title button sits, from the top-left corner, in pixels.
constexpr int kTitleMargin = 6;

/// The snap marker's side, in pixels, and how far its label sits from it.
constexpr int kMarkerSide = 9;
constexpr int kMarkerLabelOffset = 8;

}  // namespace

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

namespace {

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

/// The index that ends one line strip and starts the next: the fixed one
/// (GL_PRIMITIVE_RESTART_FIXED_INDEX) for 32-bit indices, which no position
/// may therefore have.
constexpr std::uint32_t kRestartIndex = std::numeric_limits<std::uint32_t>::max();

/// The most indices one draw call takes.
constexpr auto kMaxIndices = static_cast<std::size_t>(std::numeric_limits<GLsizei>::max());

/// Whether a polyline is drawn: a strip of one point or none draws nothing.
bool drawn(const core::Polyline& line) noexcept { return line.points.size() >= 2; }

/// Whether every index of `mesh` names one of its positions.
bool indices_in_range(const core::Mesh& mesh) noexcept {
    const std::size_t count = mesh.positions.size();
    return std::ranges::all_of(mesh.triangles, [count](const auto& triangle) {
        return std::ranges::all_of(triangle,
                                   [count](std::uint32_t index) { return index < count; });
    });
}

void append(std::vector<float>& positions, const core::Point3& point) {
    positions.push_back(static_cast<float>(point.x));
    positions.push_back(static_cast<float>(point.y));
    positions.push_back(static_cast<float>(point.z));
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

/// `base` mixed half and half with the highlight colour.
std::array<float, 3> highlighted_colour(const std::array<float, 3>& base) noexcept {
    const std::array<float, 3> highlight = gl_colour(Token::ViewHighlight);
    return {(base[0] + highlight[0]) / 2, (base[1] + highlight[1]) / 2,
            (base[2] + highlight[2]) / 2};
}

/// `box` merged into `into`, either of which may be no box.
void merge_into(std::optional<core::Aabb>& into, const std::optional<core::Aabb>& box) noexcept {
    if (box) {
        into = into ? merged(*into, *box) : *box;
    }
}

}  // namespace

Viewport::Viewport(core::StandardView view)
    : view_{view},
      camera_{core::Camera::standard(view)},
      title_{&make_child<QToolButton>(*this)},
      title_menu_{&make_child<QMenu>(*title_)},
      maximise_{title_menu_->addAction(tr("Maximise"))},
      marker_{&make_child<QLabel>(*this)},
      marker_label_{&make_child<QLabel>(*this)} {
    QSurfaceFormat format;
    format.setVersion(kGlMajorVersion, kGlMinorVersion);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(kDepthBits);
    setFormat(format);

    // The title's and the marker's looks are the theme's (`theme_stylesheet`),
    // which finds them by these object names.
    title_->setObjectName(u"view_title"_s);
    title_->setText(view_title(view));
    title_->setPopupMode(QToolButton::InstantPopup);
    title_->setFocusPolicy(Qt::NoFocus);
    title_->setMenu(title_menu_);
    title_->move(kTitleMargin, kTitleMargin);
    title_->adjustSize();
    maximise_->setObjectName(u"view_maximise"_s);
    maximise_->setCheckable(true);
    connect(maximise_, &QAction::triggered, this, &Viewport::maximise_toggled);
    QAction* zoom = title_menu_->addAction(tr("Zoom Extents"));
    zoom->setObjectName(u"view_zoom_extents"_s);
    connect(zoom, &QAction::triggered, this, &Viewport::zoom_extents);
    QAction* reset = title_menu_->addAction(tr("Reset Camera"));
    reset->setObjectName(u"view_reset_camera"_s);
    connect(reset, &QAction::triggered, this, &Viewport::reset_camera);
    title_->installEventFilter(this);

    // Moves with no button held are what `hovered` reports.
    setMouseTracking(true);
    marker_->setObjectName(u"snap_marker"_s);
    marker_->setFixedSize(kMarkerSide, kMarkerSide);
    marker_label_->setObjectName(u"snap_label"_s);
    for (QLabel* part : {marker_, marker_label_}) {
        part->setAttribute(Qt::WA_TransparentForMouseEvents);
        part->hide();
    }
}

Viewport::~Viewport() { release_gl(); }

std::optional<Viewport::Prepared> Viewport::prepare(const SceneItem& item) {
    const core::Mesh& mesh = item.mesh.get();
    const core::Wireframe& wireframe = item.edges.get();
    if (!indices_in_range(mesh)) {
        qWarning("Viewport: a mesh with an index out of range is not drawn");
        return std::nullopt;
    }
    // Every count must fit what one draw call takes, and every position an
    // index short of the restart index.
    std::size_t points = 0;
    std::size_t strips = 0;
    for (const core::Polyline& line : wireframe.edges) {
        if (drawn(line)) {
            points += line.points.size();
            ++strips;
        }
    }
    const std::size_t positions = mesh.positions.size() + points;
    const std::size_t edge_indices = strips > 0 ? points + strips - 1 : 0;
    if (positions > kRestartIndex || mesh.triangles.size() > kMaxIndices / 3 ||
        edge_indices > kMaxIndices) {
        qWarning("Viewport: an object too large to draw in one call is not drawn");
        return std::nullopt;
    }

    Prepared prepared;
    prepared.positions.reserve(positions * 3);
    for (const core::Point3& point : mesh.positions) {
        append(prepared.positions, point);
    }
    prepared.triangles.reserve(mesh.triangles.size() * 3);
    for (const auto& triangle : mesh.triangles) {
        prepared.triangles.insert(prepared.triangles.end(), triangle.begin(), triangle.end());
    }
    // The checks above keep every index below kRestartIndex.
    auto next = static_cast<std::uint32_t>(mesh.positions.size());
    prepared.edges.reserve(edge_indices);
    for (const core::Polyline& line : wireframe.edges) {
        if (!drawn(line)) {
            continue;
        }
        if (!prepared.edges.empty()) {
            prepared.edges.push_back(kRestartIndex);
        }
        for (const core::Point3& point : line.points) {
            append(prepared.positions, point);
            prepared.edges.push_back(next);
            ++next;
        }
    }
    prepared.bounds = core::bounds(mesh);
    merge_into(prepared.bounds, core::bounds(wireframe));
    return prepared;
}

void Viewport::set_scene(std::span<const SceneItem> items) {
    std::map<geometry::ObjectId, Item> kept;
    std::vector<geometry::ObjectId> order;
    order.reserve(items.size());
    std::optional<core::Aabb> bounds;
    for (const SceneItem& item : items) {
        if (kept.contains(item.id)) {
            qWarning("Viewport: an object given twice is drawn once");
            continue;
        }
        // What the view already holds of the object, taken out of items_:
        // whatever is left there afterwards has left the scene.
        auto held = items_.extract(item.id);
        Item next;
        if (held && held.mapped().revision == item.revision) {
            next = std::move(held.mapped());
        } else {
            if (held) {
                const std::optional<Uploaded>& uploaded = held.mapped().uploaded;
                if (uploaded) {
                    retired_.push_back(*uploaded);
                }
            }
            std::optional<Prepared> prepared = prepare(item);
            if (!prepared) {
                continue;
            }
            ++reads_;
            next.revision = item.revision;
            next.prepared = *std::move(prepared);
        }
        next.colour = {item.colour.redF(), item.colour.greenF(), item.colour.blueF()};
        merge_into(bounds, next.prepared.bounds);
        order.push_back(item.id);
        kept.emplace(item.id, std::move(next));
    }
    for (const auto& [id, gone] : items_) {
        if (gone.uploaded) {
            retired_.push_back(*gone.uploaded);
        }
    }
    items_ = std::move(kept);
    order_ = std::move(order);
    scene_bounds_ = bounds;
    // A scene of another size must not be clipped before the next fit.
    if (scene_bounds_) {
        camera_.hold(*scene_bounds_);
    }
    update();
}

void Viewport::set_highlighted(std::span<const geometry::ObjectId> ids) {
    std::set<geometry::ObjectId> wanted(ids.begin(), ids.end());
    if (wanted != highlighted_) {
        highlighted_ = std::move(wanted);
        update();
    }
}

void Viewport::set_overlay(std::span<const core::Polyline> lines) {
    std::size_t points = 0;
    std::size_t strips = 0;
    for (const core::Polyline& line : lines) {
        if (drawn(line)) {
            points += line.points.size();
            ++strips;
        }
    }
    std::size_t indices = strips > 0 ? points + strips - 1 : 0;
    if (points > kRestartIndex || indices > kMaxIndices) {
        // Drawn as no overlay, rather than as the lines it replaces.
        qWarning("Viewport: an overlay too large to draw in one call is not drawn");
        lines = {};
        points = 0;
        strips = 0;
        indices = 0;
    }
    Prepared next;
    next.positions.reserve(points * 3);
    next.edges.reserve(indices);
    std::uint32_t index = 0;  // Below kRestartIndex, as checked.
    for (const core::Polyline& line : lines) {
        if (!drawn(line)) {
            continue;
        }
        if (!next.edges.empty()) {
            next.edges.push_back(kRestartIndex);
        }
        for (const core::Point3& point : line.points) {
            append(next.positions, point);
            next.edges.push_back(index);
            ++index;
        }
    }
    if (overlay_uploaded_) {
        retired_.push_back(*overlay_uploaded_);
        overlay_uploaded_.reset();
    }
    overlay_ = std::move(next);
    overlay_lines_ = strips;
    update();
}

void Viewport::set_marker(const std::optional<core::Point3>& point, const QString& text) {
    std::optional<QPoint> pixel;
    if (point) {
        // The camera the marker is placed with must be the one painted.
        apply_pending_fit();
        const core::Mat4 to_clip = camera_.projection(aspect()) * camera_.view();
        const core::Vec3 at{.x = static_cast<float>(point->x),
                            .y = static_cast<float>(point->y),
                            .z = static_cast<float>(point->z)};
        // Clip-space w: positive in front of the eye, and only there does
        // the point land on the screen.
        constexpr std::size_t kW = 3;
        const float w = (to_clip.at(kW, 0) * at.x) + (to_clip.at(kW, 1) * at.y) +
                        (to_clip.at(kW, 2) * at.z) + to_clip.at(kW, kW);
        if (w > 0.0F) {
            const core::Vec3 ndc = core::transform_point(to_clip, at);
            const float half_width = static_cast<float>(width()) / 2;
            const float half_height = static_cast<float>(height()) / 2;
            pixel = QPoint(static_cast<int>(std::lround((ndc.x + 1.0F) * half_width)),
                           static_cast<int>(std::lround((1.0F - ndc.y) * half_height)));
        }
    }
    if (!pixel) {
        marker_->hide();
        marker_label_->hide();
        return;
    }
    marker_->move(*pixel - QPoint(kMarkerSide / 2, kMarkerSide / 2));
    marker_->show();
    marker_->raise();
    if (text.isEmpty()) {
        marker_label_->hide();
        return;
    }
    marker_label_->setText(text);
    marker_label_->adjustSize();
    marker_label_->move(*pixel + QPoint(kMarkerLabelOffset, kMarkerLabelOffset));
    marker_label_->show();
    marker_label_->raise();
}

void Viewport::set_gumball(const std::optional<core::Point3>& centre) {
    // Placed again, the gumball may have left the cursor: the highlight
    // waits for the next move over the view. The handle a drag holds
    // stays lit.
    if (gumball_drag_ != GumballDrag::Dragging || !centre) {
        hovered_handle_.reset();
    }
    gumball_ = centre;
    update();
}

std::vector<core::GumballLine> Viewport::gumball_lines() {
    if (!gumball_) {
        return {};
    }
    // The camera the handles are placed with must be the one painted.
    apply_pending_fit();
    return core::gumball_lines(*gumball_, camera_, static_cast<float>(std::max(height(), 1)));
}

void Viewport::end_gumball_drag() noexcept {
    if (gumball_drag_ == GumballDrag::Dragging) {
        gumball_drag_ = GumballDrag::Ended;
        hovered_handle_.reset();
        update();
    }
}

void Viewport::set_preview(std::span<const geometry::ObjectId> ids, const core::Mat4& placement) {
    previewed_ = std::set<geometry::ObjectId>(ids.begin(), ids.end());
    preview_ = placement;
    update();
}

void Viewport::clear_preview() {
    if (!previewed_.empty()) {
        previewed_.clear();
        preview_ = core::Mat4::identity();
        update();
    }
}

void Viewport::hover_handle(const PickRequest& request) {
    std::optional<core::Handle> under;
    if (gumball_) {
        const std::vector<core::GumballLine> lines = gumball_lines();
        under = core::hit_handle(lines, request.view_projection, request.width, request.height,
                                 request.x, request.y);
    }
    if (under != hovered_handle_) {
        hovered_handle_ = under;
        update();
    }
}

void Viewport::set_construction_grid(bool shown) {
    if (shown != construction_grid_) {
        construction_grid_ = shown;
        update();
    }
}

bool Viewport::minor_grid_shown() const noexcept {
    // Half the millimetres the view's height shows at the target, in both
    // projections (`core::Camera`).
    const float half_height = camera_.distance() * std::tan(core::Camera::kFieldOfView / 2);
    return static_cast<float>(height()) >= kMinorGridPixels * 2 * half_height;
}

void Viewport::zoom_extents() {
    set_marker(std::nullopt, {});  // The fit moves what it marks.
    fit_pending_ = true;
    update();
}

void Viewport::reset_camera() {
    set_marker(std::nullopt, {});  // The new camera moves what it marks.
    camera_ = core::Camera::standard(view_);
    fit_pending_ = false;  // A fit still to come would move it again.
    if (scene_bounds_) {
        camera_.hold(*scene_bounds_);
    }
    update();
}

void Viewport::show_maximised(bool maximised) { maximise_->setChecked(maximised); }

void Viewport::add_title_action(QAction& action) {
    if (!title_extras_) {
        title_menu_->addSeparator();
        title_extras_ = true;
    }
    title_menu_->addAction(&action);
}

float Viewport::aspect() const noexcept {
    return height() > 0 ? static_cast<float>(width()) / static_cast<float>(height()) : 1.0F;
}

core::Camera Viewport::camera_shown() const noexcept {
    core::Camera shown = camera_;
    if (fit_pending_ && scene_bounds_) {
        shown.fit(*scene_bounds_, aspect());
    }
    return shown;
}

void Viewport::apply_pending_fit() noexcept {
    camera_ = camera_shown();
    fit_pending_ = false;
}

PickRequest Viewport::pick_request(QPointF position) noexcept {
    // A click may come before the paint that would have fitted the camera:
    // it must pick in the view the user asked for.
    apply_pending_fit();
    const auto width_px = static_cast<float>(std::max(width(), 1));
    const auto height_px = static_cast<float>(std::max(height(), 1));
    const auto x = static_cast<float>(position.x());
    const auto y = static_cast<float>(position.y());
    // Pixels to normalised device coordinates: +y up, where Qt's y grows down.
    const float ndc_x = (2.0F * x / width_px) - 1.0F;
    const float ndc_y = 1.0F - (2.0F * y / height_px);
    return {.view = view_,
            .ray = camera_.ray_at(ndc_x, ndc_y, aspect()),
            .view_projection = camera_.projection(aspect()) * camera_.view(),
            .width = width_px,
            .height = height_px,
            .x = x,
            .y = y};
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
        if (renders_) {
            // The gumball's points change with every camera move: one
            // buffer, filled again at each paint.
            gl.glCreateVertexArrays(1, &gumball_array_);
            gl.glCreateBuffers(1, &gumball_buffer_);
            gl.glVertexArrayVertexBuffer(gumball_array_, kPositionBinding, gumball_buffer_, 0,
                                         3 * sizeof(float));
            gl.glEnableVertexArrayAttrib(gumball_array_, kPositionAttribute);
            gl.glVertexArrayAttribFormat(gumball_array_, kPositionAttribute, 3, GL_FLOAT, GL_FALSE,
                                         0);
            gl.glVertexArrayAttribBinding(gumball_array_, kPositionAttribute, kPositionBinding);
            upload_grid(gl);
        } else {
            title = tr("%1 (the shaders failed; see the log)").arg(title);
        }
    } else {
        qWarning("Viewport: OpenGL %d.%d is not 4.5 core; the view draws nothing",
                 context()->format().majorVersion(), context()->format().minorVersion());
        gl_.reset();
        title = tr("%1 (needs OpenGL 4.5)").arg(title);
    }
    title_->setText(title);
    // An error is drawn in the danger colour (`#view_title[error="true"]`):
    // the style sheet reads the property again only when re-polished.
    title_->setProperty("error", !renders_);
    title_->style()->unpolish(title_);
    title_->style()->polish(title_);
    title_->adjustSize();
}

void Viewport::paintGL() {
    // Fitted here even when nothing is drawn: clicks pick in this camera.
    apply_pending_fit();
    if (!renders_ || !gl_.has_value()) {
        // Plain background, through OpenGL 1.0 calls that any context has:
        // a framebuffer nobody clears holds whatever the driver left there.
        QOpenGLFunctions& basic = *context()->functions();
        const std::array<float, 3> clear = gl_colour(Token::ViewBackground);
        basic.glClearColor(clear.at(0), clear.at(1), clear.at(2), 1.0F);
        basic.glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    QOpenGLFunctions_4_5_Core& gl = *gl_;
    release_retired(gl);
    upload_missing(gl);

    const std::array<float, 3> clear = gl_colour(Token::ViewBackground);
    gl.glClearColor(clear.at(0), clear.at(1), clear.at(2), 1.0F);
    gl.glClear(GL_COLOR_BUFFER_BIT);
    gl.glClear(GL_DEPTH_BUFFER_BIT);
    gl.glEnable(GL_DEPTH_TEST);
    gl.glDepthFunc(GL_LEQUAL);

    const core::Mat4 model_view = camera_.view();
    const core::Mat4 projection = camera_.projection(aspect());
    // An object a preview places is drawn with the placement first.
    const core::Mat4 placed_view = model_view * preview_;
    const auto place = [&gl, &model_view, &placed_view, this](GLuint program,
                                                              geometry::ObjectId id) {
        const core::Mat4& matrix = previewed_.contains(id) ? placed_view : model_view;
        gl.glProgramUniformMatrix4fv(program, kModelViewLocation, 1, GL_FALSE,
                                     matrix.elements().data());
    };
    for (const GLuint program : {shaded_program_, edge_program_}) {
        gl.glProgramUniformMatrix4fv(program, kModelViewLocation, 1, GL_FALSE,
                                     model_view.elements().data());
        gl.glProgramUniformMatrix4fv(program, kProjectionLocation, 1, GL_FALSE,
                                     projection.elements().data());
    }

    paint_grid(gl);

    // The faces, pushed back a little so that their borders, drawn at the
    // same depth after them, win the depth test.
    gl.glUseProgram(shaded_program_);
    gl.glEnable(GL_POLYGON_OFFSET_FILL);
    gl.glPolygonOffset(1.0F, 1.0F);
    for (const geometry::ObjectId id : order_) {
        const Item& item = items_.at(id);
        // upload_missing has just made every item's OpenGL objects.
        if (item.uploaded && item.uploaded->triangle_indices > 0) {
            const Uploaded& uploaded = *item.uploaded;
            const std::array<float, 3> face_colour =
                highlighted_.contains(id) ? highlighted_colour(item.colour) : item.colour;
            place(shaded_program_, id);
            gl.glProgramUniform3fv(shaded_program_, kColourLocation, 1, face_colour.data());
            gl.glVertexArrayElementBuffer(uploaded.vertex_array, uploaded.triangle_buffer);
            gl.glBindVertexArray(uploaded.vertex_array);
            gl.glDrawElements(GL_TRIANGLES, uploaded.triangle_indices, GL_UNSIGNED_INT, nullptr);
        }
    }
    gl.glDisable(GL_POLYGON_OFFSET_FILL);

    // The edges, as line strips apart by the restart index. A selected
    // object's are drawn in the highlight colour, not wider: a forward-
    // compatible core context, which Qt asks for, takes no line width
    // above 1.
    gl.glUseProgram(edge_program_);
    gl.glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    const auto draw_edges = [&gl](const Uploaded& uploaded) {
        gl.glVertexArrayElementBuffer(uploaded.vertex_array, uploaded.edge_buffer);
        gl.glBindVertexArray(uploaded.vertex_array);
        gl.glDrawElements(GL_LINE_STRIP, uploaded.edge_indices, GL_UNSIGNED_INT, nullptr);
    };
    // First, so that none covers a curve.
    paint_outlines(gl, [&place, this](geometry::ObjectId id) { place(edge_program_, id); });
    for (const geometry::ObjectId id : order_) {
        const Item& item = items_.at(id);
        if (item.uploaded && item.uploaded->edge_indices > 0) {
            const Uploaded& uploaded = *item.uploaded;
            // The borders of faces are dark against them; an object with no
            // faces, a curve, is its edges alone, drawn in its own colour.
            std::array<float, 3> edge_colour = item.colour;
            if (highlighted_.contains(id)) {
                edge_colour = gl_colour(Token::ViewHighlight);
            } else if (uploaded.triangle_indices > 0) {
                edge_colour = gl_colour(Token::ViewEdge);
            }
            place(edge_program_, id);
            gl.glProgramUniform3fv(edge_program_, kColourLocation, 1, edge_colour.data());
            draw_edges(uploaded);
        }
    }
    // Back to the scene's own matrix, for the overlay and the gumball.
    gl.glProgramUniformMatrix4fv(edge_program_, kModelViewLocation, 1, GL_FALSE,
                                 model_view.elements().data());
    // The overlay last, so that a picked edge wins the depth test against
    // the same edge drawn as part of its object.
    if (overlay_uploaded_ && overlay_uploaded_->edge_indices > 0) {
        gl.glProgramUniform3fv(edge_program_, kColourLocation, 1,
                               gl_colour(Token::ViewPicked).data());
        draw_edges(*overlay_uploaded_);
    }
    gl.glDisable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    paint_gumball(gl, model_view);
    gl.glBindVertexArray(0);
    gl.glUseProgram(0);
}

// Needs the context current, and the edge program in use.
void Viewport::paint_outlines(QOpenGLFunctions_4_5_Core& gl,
                              const std::function<void(geometry::ObjectId)>& place) {
    // Each is its curve moved a pixel every way. They write no depth, or a curve that goes away
    // from the eye would lose to the nearer end of its outline beside it.
    gl.glDepthMask(GL_FALSE);
    gl.glProgramUniform3fv(edge_program_, kColourLocation, 1, gl_colour(Token::ViewOutline).data());
    const double pixels = devicePixelRatioF();
    const auto across = static_cast<float>(2.0 / (width() * pixels));
    const auto up = static_cast<float>(2.0 / (height() * pixels));
    for (const geometry::ObjectId id : order_) {
        const Item& item = items_.at(id);
        if (!item.uploaded || item.uploaded->edge_indices == 0 ||
            item.uploaded->triangle_indices > 0 || highlighted_.contains(id) ||
            core::contrast_ratio(rgb_of(item.colour), colour(Token::ViewBackground)) >=
                kLostCurve) {
            continue;
        }
        const Uploaded& uploaded = *item.uploaded;
        place(id);
        gl.glVertexArrayElementBuffer(uploaded.vertex_array, uploaded.edge_buffer);
        gl.glBindVertexArray(uploaded.vertex_array);
        for (const auto& [x, y] : kAround) {
            gl.glProgramUniform2f(edge_program_, kShiftLocation, x * across, y * up);
            gl.glDrawElements(GL_LINE_STRIP, uploaded.edge_indices, GL_UNSIGNED_INT, nullptr);
        }
    }
    gl.glProgramUniform2f(edge_program_, kShiftLocation, 0.0F, 0.0F);
    gl.glDepthMask(GL_TRUE);
}

Viewport::Uploaded Viewport::upload(QOpenGLFunctions_4_5_Core& gl, const Prepared& prepared) {
    Uploaded uploaded;
    gl.glCreateVertexArrays(1, &uploaded.vertex_array);
    gl.glCreateBuffers(1, &uploaded.position_buffer);
    gl.glCreateBuffers(1, &uploaded.triangle_buffer);
    gl.glCreateBuffers(1, &uploaded.edge_buffer);
    // prepare kept only objects whose index counts, triangles and edges
    // both, fit a GLsizei.
    uploaded.triangle_indices = static_cast<GLsizei>(prepared.triangles.size());
    uploaded.edge_indices = static_cast<GLsizei>(prepared.edges.size());

    gl.glNamedBufferData(uploaded.position_buffer, byte_size(prepared.positions),
                         prepared.positions.data(), GL_STATIC_DRAW);
    gl.glNamedBufferData(uploaded.triangle_buffer, byte_size(prepared.triangles),
                         prepared.triangles.data(), GL_STATIC_DRAW);
    gl.glNamedBufferData(uploaded.edge_buffer, byte_size(prepared.edges), prepared.edges.data(),
                         GL_STATIC_DRAW);

    gl.glVertexArrayVertexBuffer(uploaded.vertex_array, kPositionBinding, uploaded.position_buffer,
                                 0, 3 * sizeof(float));
    gl.glEnableVertexArrayAttrib(uploaded.vertex_array, kPositionAttribute);
    gl.glVertexArrayAttribFormat(uploaded.vertex_array, kPositionAttribute, 3, GL_FLOAT, GL_FALSE,
                                 0);
    gl.glVertexArrayAttribBinding(uploaded.vertex_array, kPositionAttribute, kPositionBinding);
    return uploaded;
}

void Viewport::release(QOpenGLFunctions_4_5_Core& gl, const Uploaded& uploaded) {
    gl.glDeleteVertexArrays(1, &uploaded.vertex_array);
    gl.glDeleteBuffers(1, &uploaded.position_buffer);
    gl.glDeleteBuffers(1, &uploaded.triangle_buffer);
    gl.glDeleteBuffers(1, &uploaded.edge_buffer);
}

// Needs the context current, and the edge program in use.
void Viewport::paint_gumball(QOpenGLFunctions_4_5_Core& gl, const core::Mat4& view) {
    const std::vector<core::GumballLine> lines = gumball_lines();
    if (lines.empty() || gumball_array_ == 0) {
        return;
    }
    std::vector<float> positions;
    for (const core::GumballLine& line : lines) {
        for (const core::Point3& point : line.line.points) {
            append(positions, point);
        }
    }
    gl.glNamedBufferData(gumball_buffer_, byte_size(positions), positions.data(), GL_STREAM_DRAW);
    gl.glProgramUniformMatrix4fv(edge_program_, kModelViewLocation, 1, GL_FALSE,
                                 view.elements().data());
    // Over everything: a handle behind an object can still be taken.
    gl.glDisable(GL_DEPTH_TEST);
    gl.glBindVertexArray(gumball_array_);
    GLint first = 0;
    for (const core::GumballLine& line : lines) {
        const auto count = static_cast<GLsizei>(line.line.points.size());
        Token handle_colour = Token::ViewHandleZ;
        if (hovered_handle_ == line.handle) {
            handle_colour = Token::ViewHighlight;
        } else if (line.handle.axis == core::GumballAxis::X) {
            handle_colour = Token::ViewHandleX;
        } else if (line.handle.axis == core::GumballAxis::Y) {
            handle_colour = Token::ViewHandleY;
        }
        gl.glProgramUniform3fv(edge_program_, kColourLocation, 1, gl_colour(handle_colour).data());
        gl.glDrawArrays(GL_LINE_STRIP, first, count);
        first += count;
    }
    gl.glEnable(GL_DEPTH_TEST);
}

// Needs the context current.
void Viewport::upload_grid(QOpenGLFunctions_4_5_Core& gl) {
    const std::vector<core::GridLine> lines = core::grid_lines(core::plane_for(view_));
    std::vector<float> positions;
    constexpr std::size_t kFloatsPerLine = 6;  // Two points, x, y, z each.
    positions.reserve(lines.size() * kFloatsPerLine);
    grid_points_ = {};
    // grid_lines groups the lines by kind, as the counts take them.
    for (const core::GridLine& line : lines) {
        append(positions, line.from);
        append(positions, line.to);
        grid_points_.at(std::to_underlying(line.kind)) += 2;
    }
    gl.glCreateVertexArrays(1, &grid_array_);
    gl.glCreateBuffers(1, &grid_buffer_);
    gl.glNamedBufferData(grid_buffer_, byte_size(positions), positions.data(), GL_STATIC_DRAW);
    gl.glVertexArrayVertexBuffer(grid_array_, kPositionBinding, grid_buffer_, 0, 3 * sizeof(float));
    gl.glEnableVertexArrayAttrib(grid_array_, kPositionAttribute);
    gl.glVertexArrayAttribFormat(grid_array_, kPositionAttribute, 3, GL_FLOAT, GL_FALSE, 0);
    gl.glVertexArrayAttribBinding(grid_array_, kPositionAttribute, kPositionBinding);
}

// Needs the context current, and the edge program's matrices set.
void Viewport::paint_grid(QOpenGLFunctions_4_5_Core& gl) {
    if (!construction_grid_ || grid_array_ == 0) {
        return;
    }
    // In core::GridLineKind order, as grid_points_ counts them.
    constexpr std::array kColours{Token::ViewGridMinor, Token::ViewGridMajor, Token::ViewAxisX,
                                  Token::ViewAxisY};
    static_assert(kColours.size() == std::tuple_size_v<decltype(grid_points_)>);
    const bool minor = minor_grid_shown();
    // Under everything drawn after it, whatever its depth: it writes none.
    // The clip planes hold the scene, not the grid, which lies in a fixed
    // plane: clamped, the grid is drawn however far it is from the target.
    gl.glDepthMask(GL_FALSE);
    gl.glEnable(GL_DEPTH_CLAMP);
    gl.glUseProgram(edge_program_);
    gl.glBindVertexArray(grid_array_);
    GLint first = 0;
    for (std::size_t kind = 0; kind < kColours.size(); ++kind) {
        const GLsizei count = grid_points_.at(kind);
        if (kind != std::to_underlying(core::GridLineKind::Minor) || minor) {
            gl.glProgramUniform3fv(edge_program_, kColourLocation, 1,
                                   gl_colour(kColours.at(kind)).data());
            gl.glDrawArrays(GL_LINES, first, count);
        }
        first += count;
    }
    gl.glDisable(GL_DEPTH_CLAMP);
    gl.glDepthMask(GL_TRUE);
}

// Needs the context current.
void Viewport::upload_missing(QOpenGLFunctions_4_5_Core& gl) {
    for (auto& [id, item] : items_) {
        if (!item.uploaded) {
            item.uploaded = upload(gl, item.prepared);
        }
    }
    if (!overlay_uploaded_ && !overlay_.edges.empty()) {
        overlay_uploaded_ = upload(gl, overlay_);
    }
}

// Needs the context current.
void Viewport::release_retired(QOpenGLFunctions_4_5_Core& gl) {
    for (const Uploaded& uploaded : retired_) {
        release(gl, uploaded);
    }
    retired_.clear();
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
    const bool holds_uploads = overlay_uploaded_.has_value() || !retired_.empty() ||
                               std::ranges::any_of(items_, [](const auto& entry) {
                                   return entry.second.uploaded.has_value();
                               });
    if (shaded_program_ == 0 && edge_program_ == 0 && !holds_uploads) {
        gl_.reset();
        return;
    }
    makeCurrent();
    release_retired(gl);
    // The CPU form stays, to be uploaded into the next context.
    for (auto& [id, item] : items_) {
        if (item.uploaded) {
            release(gl, *item.uploaded);
            item.uploaded.reset();
        }
    }
    if (overlay_uploaded_) {
        release(gl, *overlay_uploaded_);
        overlay_uploaded_.reset();
    }
    gl.glDeleteProgram(shaded_program_);
    gl.glDeleteProgram(edge_program_);
    shaded_program_ = 0;
    edge_program_ = 0;
    gl.glDeleteVertexArrays(1, &gumball_array_);
    gl.glDeleteBuffers(1, &gumball_buffer_);
    gumball_array_ = 0;
    gumball_buffer_ = 0;
    gl.glDeleteVertexArrays(1, &grid_array_);
    gl.glDeleteBuffers(1, &grid_buffer_);
    grid_array_ = 0;
    grid_buffer_ = 0;
    gl_.reset();
    doneCurrent();
}

void Viewport::forget_lost_release(Qt::MouseButtons held) noexcept {
    if (gumball_drag_ == GumballDrag::Ended && !held.testFlag(Qt::LeftButton)) {
        gumball_drag_ = GumballDrag::None;
    }
}

bool Viewport::press_gumball(QMouseEvent* event) {
    // A new press of the left button: the last one's release went elsewhere.
    if (event->button() == Qt::LeftButton) {
        forget_lost_release(Qt::NoButton);
    }
    if (event->button() != Qt::LeftButton || gumball_drag_ != GumballDrag::None || !gumball_) {
        return false;
    }
    const PickRequest request = pick_request(event->position());
    const std::vector<core::GumballLine> lines = gumball_lines();
    const std::optional<core::Handle> handle = core::hit_handle(
        lines, request.view_projection, request.width, request.height, request.x, request.y);
    if (!handle) {
        return false;
    }
    // A drag of the handle, not a click: nor half of a double-click.
    gumball_drag_ = GumballDrag::Dragging;
    hovered_handle_ = handle;
    left_pressed_at_.reset();
    last_click_at_.reset();
    set_marker(std::nullopt, {});
    event->accept();
    update();
    Q_EMIT this->gumball_pressed(*handle, request);
    return true;
}

void Viewport::mousePressEvent(QMouseEvent* event) {
    if (press_gumball(event)) {
        return;
    }
    if (event->button() == Qt::LeftButton) {
        left_pressed_at_ = event->position().toPoint();
        event->accept();
        return;
    }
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
    forget_lost_release(event->buttons());
    if (gumball_drag_ != GumballDrag::None && drag_ == Drag::None) {
        if (gumball_drag_ == GumballDrag::Dragging) {
            Q_EMIT this->gumball_dragged(pick_request(event->position()));
        }
        event->accept();
        return;
    }
    if (drag_ == Drag::None) {
        if (event->buttons() == Qt::NoButton) {
            const PickRequest request = pick_request(event->position());
            hover_handle(request);
            Q_EMIT this->hovered(request);
        }
        QOpenGLWidget::mouseMoveEvent(event);
        return;
    }
    set_marker(std::nullopt, {});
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
    if (event->button() == Qt::LeftButton && gumball_drag_ != GumballDrag::None) {
        const bool dragging = gumball_drag_ == GumballDrag::Dragging;
        gumball_drag_ = GumballDrag::None;
        event->accept();
        if (dragging) {
            Q_EMIT this->gumball_released(pick_request(event->position()));
        }
        // What is under the cursor now: the gumball may have moved.
        hover_handle(pick_request(event->position()));
        return;
    }
    if (event->button() == Qt::LeftButton && left_pressed_at_) {
        const QPoint moved = event->position().toPoint() - *left_pressed_at_;
        left_pressed_at_.reset();
        event->accept();
        if (moved.manhattanLength() < QApplication::startDragDistance()) {
            last_click_at_ = event->position().toPoint();
            Q_EMIT this->clicked(pick_request(event->position()), event->modifiers());
        }
        return;
    }
    if (event->button() == Qt::MiddleButton && drag_ != Drag::None) {
        drag_ = Drag::None;
        event->accept();
        return;
    }
    QOpenGLWidget::mouseReleaseEvent(event);
}

void Viewport::mouseDoubleClickEvent(QMouseEvent* event) {
    // A quick second press on a handle is a drag of it, like the first.
    if (press_gumball(event)) {
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QOpenGLWidget::mouseDoubleClickEvent(event);
        return;
    }
    // The second press of two quick clicks, which Qt sends as a
    // double-click: a press like the first, whose release is a click.
    if (clicks_only_) {
        left_pressed_at_ = event->position().toPoint();
        last_click_at_.reset();
        event->accept();
        return;
    }
    // Qt sends the first click of a double-click as a click, at the same
    // place; the double-click takes it back.
    const bool withdraws =
        last_click_at_ && (event->position().toPoint() - *last_click_at_).manhattanLength() <
                              QApplication::startDragDistance();
    last_click_at_.reset();
    // The release that ends the double-click is no click of its own.
    left_pressed_at_.reset();
    event->accept();
    if (withdraws) {
        Q_EMIT click_withdrawn();
    }
    Q_EMIT double_clicked();
}

void Viewport::wheelEvent(QWheelEvent* event) {
    const auto steps = static_cast<float>(event->angleDelta().y()) / kWheelUnitsPerStep;
    if (steps == 0.0F) {
        QOpenGLWidget::wheelEvent(event);
        return;
    }
    camera_.zoom(std::pow(kZoomPerStep, steps));
    set_marker(std::nullopt, {});
    event->accept();
    update();
}

void Viewport::leaveEvent(QEvent* event) {
    if (gumball_drag_ == GumballDrag::None && hovered_handle_) {
        hovered_handle_.reset();
        update();
    }
    Q_EMIT this->hover_left();
    QOpenGLWidget::leaveEvent(event);
}

bool Viewport::eventFilter(QObject* watched, QEvent* event) {
    if (watched == title_ && event->type() == QEvent::Enter) {
        if (gumball_drag_ == GumballDrag::None && hovered_handle_) {
            hovered_handle_.reset();
            update();
        }
        Q_EMIT this->hover_left();
    }
    return QOpenGLWidget::eventFilter(watched, event);
}

void Viewport::resizeEvent(QResizeEvent* event) {
    set_marker(std::nullopt, {});  // The new size moves what it marks.
    QOpenGLWidget::resizeEvent(event);
}

}  // namespace lilivy::ui
