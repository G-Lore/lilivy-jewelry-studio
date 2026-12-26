// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/decimal_spin_box.hpp"

#include <QDoubleSpinBox>
#include <QString>
#include <QValidator>
#include <QWidget>

namespace lilivy::ui {

DecimalSpinBox::DecimalSpinBox(QWidget* parent) : QDoubleSpinBox(parent) {}

QValidator::State DecimalSpinBox::validate(QString& input, int& pos) const {
    // The field takes the text back as it is left here.
    input.replace(u',', u'.');
    return QDoubleSpinBox::validate(input, pos);
}

}  // namespace lilivy::ui
