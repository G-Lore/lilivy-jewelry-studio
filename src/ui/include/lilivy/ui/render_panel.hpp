// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QPixmap>
#include <QScrollArea>
#include <QSize>
#include <QString>
#include <QWidget>

#include "lilivy/ui/studio_settings.hpp"

class QAction;
class QEvent;
class QLabel;
class QPaintEvent;
class QProgressBar;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace lilivy::ui {

class RenderStudio;

/// Shows a picture whole, as large as fits, over a chequered ground where it
/// is see-through.
class PictureView final : public QWidget {
public:
    PictureView();

    /// Shows `picture` from now on, or with a null one that there is none.
    void show_picture(const QImage& picture);

    /// What is shown.
    [[nodiscard]] const QImage& picture() const noexcept { return picture_; }

    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage picture_;
    QPixmap scaled_;  // `picture_` at the size it was last drawn at.
};

/// The Render dock's content: the picture (object name `render_picture`), how
/// it is going (`render_status`, `render_progress`), what the studio is set to
/// (a combo box for each `StudioChoice`: `render_view`, `render_size`,
/// `render_quality`, `render_lighting`, `render_backdrop`, `render_finish`,
/// `render_metal`), and the buttons.
///
/// Render (`render_start`) is the `render` command's own action, so it runs as
/// typed (ADR019), with the settings the boxes keep as they change
/// (`keep_studio_settings`). While the studio works Stop (`render_stop`)
/// stands in its place, and the boxes stay live: they are for the next
/// picture. Save As… (`render_save`) asks for a file and has the studio write
/// the picture, or its scene for Blender, there.
///
/// Under them is the batch (`BatchPanel`), whose Render Batch asks for a
/// command (`command_asked`); while one runs, the status counts its pictures.
///
/// Below is which Blender renders (`render_blender`), with Locate…
/// (`render_locate`), to choose one, and Test (`render_test`), to look for one
/// now; and, when there is none, where to get it (`render_get_blender`).
class RenderPanel final : public QScrollArea {
    Q_OBJECT

public:
    /// `studio` must outlive the panel; `render`, the `render` command's
    /// action, must too.
    RenderPanel(RenderStudio& studio, QAction& render);

    /// Never narrower than what it holds: it has no bar to scroll sideways, so
    /// what did not fit would be cut, and texts are longer in some languages.
    [[nodiscard]] QSize minimumSizeHint() const override;

Q_SIGNALS:
    /// `line` is a command for the command line to run.
    void command_asked(const QString& line);

protected:
    /// Passes on that what it holds is laid out anew, and may ask for more width.
    bool event(QEvent* event) override;
    /// Keeps the wheel, turned to scroll the panel, from changing a box.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void add_choices(QWidget& content, QVBoxLayout& column);
    /// Shows and enables what goes with what the studio is doing.
    void phase_changed();
    /// Says why there is no Blender, and how to get one.
    void blender_missing(const QString& reason);
    void choose_file();
    void choose_blender();

    RenderStudio* studio_;  // Not owned; outlives the panel.
    StudioSettings settings_;
    // Children of the panel's content, which owns them.
    PictureView* picture_ = nullptr;
    QLabel* status_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QToolButton* render_ = nullptr;
    QPushButton* stop_ = nullptr;
    QPushButton* save_ = nullptr;
    QLabel* blender_ = nullptr;
    QLabel* get_blender_ = nullptr;
    QPushButton* locate_ = nullptr;
    QPushButton* test_ = nullptr;
};

}  // namespace lilivy::ui
