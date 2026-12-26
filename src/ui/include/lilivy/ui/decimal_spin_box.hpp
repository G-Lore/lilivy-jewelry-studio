// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDoubleSpinBox>
#include <QString>
#include <QValidator>

class QWidget;

namespace lilivy::ui {

/// A field for a number that takes a comma, typed or pasted, as the decimal
/// point it shows. The keypads of many keyboards type one, and Qt's own field
/// drops it where the locale has a point (`install_language`), which would
/// make 15 of "1,5".
class DecimalSpinBox final : public QDoubleSpinBox {
    Q_OBJECT

public:
    explicit DecimalSpinBox(QWidget* parent = nullptr);

    [[nodiscard]] QValidator::State validate(QString& input, int& pos) const override;
};

}  // namespace lilivy::ui
