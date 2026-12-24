// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QWidget>

#include <vector>

#include "lilivy/ui/render_batch.hpp"

class QCheckBox;
class QComboBox;
class QEvent;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

namespace lilivy::ui {

class RenderStudio;

/// The Batch part of the Render dock, folded away until its header
/// (`batch_header`) is pressed. It is a batch of views and metals or a
/// turntable (`batch_kind`): the views (`batch_view_<word>`), the metals
/// (`batch_metals`) and the number of pictures (`batch_frames`), the folder
/// (`batch_folder`, chosen with `batch_choose`), and, before anything is
/// rendered, the names of the files (`batch_count`, `batch_names`). What it is
/// set to is kept as it changes (`keep_batch_settings`), and the rest of each
/// picture is what the dock's other boxes say.
///
/// Render Batch (`batch_start`) asks for the command that makes it, `batch`
/// or `turntable`, to be run as typed (ADR019). If the folder has files of
/// those names it first asks whether to write over them (`batch_replace`),
/// and says `replace` in the command if so.
class BatchPanel final : public QWidget {
    Q_OBJECT

public:
    /// `studio` must outlive the panel.
    explicit BatchPanel(RenderStudio& studio);

Q_SIGNALS:
    /// `line` is a command for the command line to run.
    void command_asked(const QString& line);

protected:
    /// Keeps the wheel, turned to scroll the dock, from changing a box.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    [[nodiscard]] BatchKind kind() const;
    [[nodiscard]] std::vector<BatchPicture> pictures() const;
    void add_views(QWidget& parent);
    void add_metals(QListWidget& list);
    /// Reads what the boxes say, keeps it, and shows what goes with it.
    void take_choices();
    /// Shows the names, and what goes with the kind of batch.
    void refresh();
    void choose_folder();
    void start();

    RenderStudio* studio_;  // Not owned; outlives the panel.
    BatchSettings settings_;
    // Children of the panel, which owns them.
    QComboBox* kind_ = nullptr;
    QWidget* views_ = nullptr;
    std::vector<QCheckBox*> view_boxes_;
    QListWidget* metals_ = nullptr;
    QWidget* turn_ = nullptr;
    QSpinBox* frames_ = nullptr;
    QLabel* folder_ = nullptr;
    QLabel* count_ = nullptr;
    QPlainTextEdit* names_ = nullptr;
    QPushButton* start_ = nullptr;
};

}  // namespace lilivy::ui
