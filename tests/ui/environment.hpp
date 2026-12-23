// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// An environment variable set for as long as a test needs it.

#include <QByteArray>
#include <QtEnvironmentVariables>

namespace lilivy::ui::test {

/// Gives an environment variable a value, and its own back at the end.
class Variable final {
public:
    Variable(const char* name, const QByteArray& value) : name_{name}, own_{qgetenv(name)} {
        qputenv(name, value);
    }
    Variable(const Variable&) = delete;
    Variable& operator=(const Variable&) = delete;
    Variable(Variable&&) = delete;
    Variable& operator=(Variable&&) = delete;
    ~Variable() {
        if (own_.isNull()) {
            qunsetenv(name_);
        } else {
            qputenv(name_, own_);
        }
    }

private:
    const char* name_;
    QByteArray own_;
};

}  // namespace lilivy::ui::test
