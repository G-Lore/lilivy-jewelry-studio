// SPDX-License-Identifier: GPL-3.0-or-later
// The forms the buttons open: what they say of their commands, the line they
// compose, and the panel that shows them, alone and in a main window.
#include "lilivy/ui/tool_panel.hpp"

#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QLineEdit>
#include <QObject>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointF>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QTest>
#include <QToolButton>
#include <QWheelEvent>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/command_line.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_form.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/decimal_spin_box.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/properties_panel.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"
#include "window_steps.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

QString qname(std::string_view name) { return QString::fromUtf8(name.data(), std::ssize(name)); }

/// The one child of `parent` that is a `Widget` named `name`.
template <typename Widget>
Widget& child(const QWidget& parent, QStringView name) {
    auto* const found = parent.findChild<Widget*>(name.toString());
    if (found == nullptr) {
        qFatal("There is no %s", qUtf8Printable(name.toString()));
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *found;
}

/// Chooses the one of `list` whose word is `word`, as the keyboard does.
void choose(QComboBox& list, const QString& word) {
    const int index = list.findData(word);
    if (index < 0) {
        qFatal("The list has no %s", qUtf8Printable(word));
    }
    list.setCurrentIndex(index);
}

/// The panel and what it needs, with no window.
struct Rig {
    DocumentController document;
    ViewportGrid grid;
    CommandPanel commands{document, grid};
    IconSet icons;
    CommandActions actions{commands, document, icons};
    ToolPanel tool{commands, actions, document};

    [[nodiscard]] QComboBox& list(const QString& field) const {
        return child<QComboBox>(tool, u"tool_"_s + field);
    }
    [[nodiscard]] DecimalSpinBox& number(const QString& field) const {
        return child<DecimalSpinBox>(tool, u"tool_"_s + field);
    }
    [[nodiscard]] QCheckBox& top() const { return child<QCheckBox>(tool, u"tool_top_width_on"_s); }
    [[nodiscard]] QPushButton& button(const QString& name) const {
        return child<QPushButton>(tool, u"tool_"_s + name);
    }
    [[nodiscard]] QString slot(int index) const {
        return child<QLabel>(tool, u"tool_slot_%1"_s.arg(index)).text();
    }
    [[nodiscard]] QString message() const {
        const auto& label = child<QLabel>(tool, u"tool_message"_s);
        return label.isHidden() ? QString{} : label.text();
    }
    void create() const { button(u"create"_s).click(); }

    [[nodiscard]] std::span<const geometry::Object> objects() const {
        return document.document().model().objects();
    }
    /// Runs `line`, which adds an object, and gives its id.
    geometry::ObjectId add(const QString& line) {
        const std::size_t before = objects().size();
        commands.run(line);
        if (objects().size() != before + 1) {
            qFatal("%s added no object", qUtf8Printable(line));
        }
        return objects().back().id;
    }
    /// A round diamond `size` mm across at (`x`, 0, 0), its table up.
    geometry::ObjectId add_gem(const QString& size, int x) {
        commands.run(u"gem round "_s + size);
        type_line(commands, u"%1,0,0"_s.arg(x));
        commands.escape();
        return objects().back().id;
    }
    [[nodiscard]] std::vector<geometry::ObjectId> selected() const {
        const auto ids = document.selection().ids();
        return {ids.begin(), ids.end()};
    }

    /// The lines the log echoed, without the mark before them.
    [[nodiscard]] QStringList run_lines() const {
        QStringList lines;
        for (const QString& line :
             child<QPlainTextEdit>(commands, u"command_log"_s).toPlainText().split(u'\n')) {
            if (line.startsWith(u"> ")) {
                lines << line.sliced(2);
            }
        }
        return lines;
    }
};

/// The argument kind a field of `kind` must stand for.
core::ArgumentKind argument_kind(FieldKind kind) {
    switch (kind) {
        case FieldKind::Choice:
        case FieldKind::GemSize:
            return core::ArgumentKind::Text;
        case FieldKind::Length:
            return core::ArgumentKind::Length;
        case FieldKind::Count:
            return core::ArgumentKind::Count;
        case FieldKind::Angle:
            return core::ArgumentKind::Angle;
        case FieldKind::Number:
            return core::ArgumentKind::Number;
    }
    std::unreachable();
}

/// A registry that has only the command of `form`, as `panel` registers it.
core::CommandRegistry registry_of(const CommandForm& form, const CommandPanel& panel) {
    const auto arguments = panel.arguments_of(form.command);
    core::CommandRegistry registry;
    if (!registry.add({.name = std::string{form.command},
                       .arguments = {arguments.begin(), arguments.end()},
                       .handler = core::HandlerId{0}})) {
        qFatal("The form's command cannot be registered");
    }
    return registry;
}

/// A main window, shown, and what the tests reach in it.
struct Shown {
    using DockWidget = KDDockWidgets::QtWidgets::DockWidget;

    DocumentController document;
    MainWindow window{document};
    CommandPanel& commands = only<CommandPanel>();
    ToolPanel& tool = only<ToolPanel>();
    PropertiesPanel& properties = only<PropertiesPanel>();

    template <typename Widget>
    [[nodiscard]] Widget& only() const {
        auto* const found = window.findChild<Widget*>();
        if (found == nullptr) {
            qFatal("The window has no %s", Widget::staticMetaObject.className());
            std::unreachable();
        }
        return *found;
    }

    bool open() {
        window.resize(1280, 800);
        window.show();
        window.activateWindow();
        // Longer than QtTest's 5 s, which a window under Valgrind can take on
        // a busy machine.
        return QTest::qWaitForWindowActive(&window, 60'000);
    }

    void press(const QString& action) const {
        auto* const found = window.findChild<QAction*>(action);
        if (found == nullptr) {
            qFatal("The window has no %s", qUtf8Printable(action));
            std::unreachable();
        }
        found->trigger();
    }
};

class ToolPanelTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void cleanup() { QSettings{}.clear(); }

    // Every form has a field for each argument its command takes, of its
    // name and kind, in order: what it composes is what the command reads.
    void a_form_has_its_commands_arguments() {
        const Rig rig;
        QVERIFY(!command_forms().empty());
        for (const CommandForm& form : command_forms()) {
            const std::span<const core::ArgumentSpec> arguments =
                rig.commands.arguments_of(form.command);
            QCOMPARE(form.fields.size(), arguments.size());
            for (std::size_t index = 0; index < arguments.size(); ++index) {
                const FormField& field = form.fields[index];
                const core::ArgumentSpec& argument = arguments[index];
                QCOMPARE(qname(field.key), QString::fromStdString(argument.name));
                QVERIFY2(argument_kind(field.kind) == argument.kind, argument.name.c_str());
                QCOMPARE(field.optional, argument.optional);
                QVERIFY2(field.tick == nullptr || field.optional, argument.name.c_str());
                QCOMPARE(field.choices != nullptr, field.kind == FieldKind::Choice);
            }
        }
        QVERIFY(form_of("ring shank") != nullptr);
        QVERIFY(form_of("ring rail") != nullptr);
        QVERIFY(form_of("ring profile") != nullptr);
        QVERIFY(form_of("gem") != nullptr);
        QVERIFY(form_of("gems along") != nullptr);
        QVERIFY(form_of("pave") != nullptr);
        QVERIFY(form_of("cutter") != nullptr);
        QVERIFY(form_of("cut gems") != nullptr);
        QVERIFY(form_of("head") != nullptr);
        QVERIFY(form_of("halo") != nullptr);
        QVERIFY(form_of("ring") == nullptr);
        QVERIFY(form_of("box") == nullptr);
        QVERIFY(rig.commands.arguments_of("ring").empty());
    }

    // Every choice of every list, in every scale, is a word its command
    // reads, and the line composed with it parses.
    void every_choice_is_read() {
        const Rig rig;
        for (const CommandForm& form : command_forms()) {
            const core::CommandRegistry registry = registry_of(form, rig.commands);
            FormValues values;
            for (const FormField& field : form.fields) {
                values.emplace(field.key, qname(field.first));
            }
            for (const FormField& field : form.fields) {
                if (field.kind != FieldKind::Choice) {
                    continue;
                }
                for (const FormChoice& choice : field.choices(values)) {
                    FormValues with = values;
                    with.insert_or_assign(std::string{field.key}, choice.word);
                    const std::string line = compose_line(form, with).toStdString();
                    const auto parsed = registry.parse(line);
                    QVERIFY2(parsed.has_value(), line.c_str());
                    QCOMPARE(parsed->arguments.size(), form.fields.size());
                    QVERIFY(!choice.title.isEmpty());
                }
            }
        }
        const CommandForm& rail = *form_of("ring rail");
        const FormField& size = rail.fields[1];
        for (const FormChoice& scale : rail.fields[0].choices({})) {
            const auto sizes = size.choices({{"scale", scale.word}});
            QVERIFY2(sizes.size() >= 30, qUtf8Printable(scale.word));
            for (const FormChoice& each : sizes) {
                QVERIFY2(core::parse_ring_size(scale.word.toStdString(), each.word.toStdString()),
                         qUtf8Printable(scale.word + u' ' + each.word));
            }
        }
    }

    // A line stops before the first field left out, and quotes what has a
    // space.
    void a_line_is_as_typed() {
        const CommandForm& shank = *form_of("ring shank");
        FormValues values{{"scale", u"us"_s}, {"size", u"7.25"_s},   {"kind", u"court"_s},
                          {"width", u"3"_s},  {"thickness", u"2"_s}, {"top thickness", u"1"_s}};
        QCOMPARE(compose_line(shank, values), u"ring shank us 7.25 court 3 2"_s);
        values.emplace("top width", u"2.5"_s);
        QCOMPARE(compose_line(shank, values), u"ring shank us 7.25 court 3 2 2.5 1"_s);
        QCOMPARE(compose_line(*form_of("ring rail"), {{"scale", u"us"_s}, {"size", u"7 1/4"_s}}),
                 u"ring rail us \"7 1/4\""_s);
    }

    // The first shank the form makes is the one a jeweller would type, and is
    // the same solid as typed.
    void a_shank_is_the_one_typed() {
        Rig rig;
        ToolPanel& tool = rig.tool;
        tool.open_form("ring shank");
        QVERIFY(tool.is_open());
        QCOMPARE(child<QToolButton>(tool, u"tool_heading"_s).text(), u"Shank"_s);
        rig.create();
        QVERIFY(!tool.is_open());
        QCOMPARE(rig.run_lines(), QStringList{u"ring shank us 7 comfort 3 1.8"_s});

        Rig typed;
        typed.commands.run(u"ring shank us 7 comfort 3 1.8"_s);
        const auto made = rig.document.document().model().objects();
        const auto wanted = typed.document.document().model().objects();
        QCOMPARE(made.size(), 1U);
        QCOMPARE(wanted.size(), 1U);
        QCOMPARE(made.front().name, wanted.front().name);
        const auto volume = geometry::volume(made.front().shape);
        QVERIFY(volume.has_value());
        QVERIFY(*volume > 0.0);
        QCOMPARE(*volume, geometry::volume(wanted.front().shape).value_or(0.0));
    }
    // The top's fields show while its box is ticked, and are typed only then.
    void the_top_is_said_when_ticked() {
        Rig rig;
        rig.tool.open_form("ring shank");
        QVERIFY(!rig.top().isChecked());
        QVERIFY(rig.number(u"top_width"_s).isHidden());
        QVERIFY(rig.number(u"top_thickness"_s).isHidden());
        QVERIFY(!rig.number(u"width"_s).isHidden());
        rig.top().click();
        QVERIFY(!rig.number(u"top_width"_s).isHidden());
        QVERIFY(!rig.number(u"top_thickness"_s).isHidden());
        rig.number(u"top_width"_s).setValue(2.25);
        rig.create();
        QCOMPARE(rig.run_lines(), QStringList{u"ring shank us 7 comfort 3 1.8 2.25 1.6"_s});
        QCOMPARE(rig.document.document().model().objects().size(), 1U);
    }

    // Changing the scale keeps the ring, and changing it back the size.
    void another_scale_is_the_same_ring() {
        Rig rig;
        rig.tool.open_form("ring rail");
        QComboBox& scale = rig.list(u"scale"_s);
        QComboBox& size = rig.list(u"size"_s);
        QCOMPARE(size.count(), 65);
        choose(scale, u"iso"_s);
        QCOMPARE(size.currentData().toString(), u"54"_s);
        QCOMPARE(size.count(), 45);
        choose(scale, u"us"_s);
        QCOMPARE(size.currentData().toString(), u"7"_s);
        // Chosen by hand, ISO 54 is US 7 all the same, as the tables have it.
        choose(scale, u"iso"_s);
        choose(size, u"55"_s);
        choose(size, u"54"_s);
        choose(scale, u"us"_s);
        QCOMPARE(size.currentData().toString(), u"7"_s);
        // Size 14 is in both lists, and is not the same ring in both.
        choose(scale, u"jp"_s);
        QCOMPARE(size.currentData().toString(), u"14"_s);
        choose(scale, u"us"_s);
        QCOMPARE(size.currentData().toString(), u"7"_s);
        // So is the one shown, chosen from its list again: no index changes.
        choose(size, u"6.75"_s);
        choose(scale, u"iso"_s);
        QCOMPARE(size.currentData().toString(), u"54"_s);
        Q_EMIT size.activated(size.currentIndex());
        choose(scale, u"us"_s);
        QCOMPARE(size.currentData().toString(), u"7"_s);
        // One chosen by hand is the ring meant from then on.
        choose(scale, u"uk"_s);
        choose(size, u"C"_s);
        choose(scale, u"iso"_s);
        QCOMPARE(size.currentData().toString(), u"40"_s);
        rig.create();
        QCOMPARE(rig.run_lines(), QStringList{u"ring rail iso 40"_s});
    }

    // Refused, the form stays as it was filled in, with the reason; put
    // right, it closes.
    void a_refusal_keeps_the_form() {
        Rig rig;
        QSignalSpy closed(&rig.tool, &ToolPanel::closed);
        rig.tool.open_form("ring profile");
        const auto& message = child<QLabel>(rig.tool, u"tool_message"_s);
        QVERIFY(message.isHidden());
        rig.number(u"width"_s).setValue(1.0);
        rig.number(u"thickness"_s).setValue(3.0);
        rig.create();
        QVERIFY(rig.tool.is_open());
        QCOMPARE(closed.size(), 0);
        QVERIFY(!message.isHidden());
        QCOMPARE(message.text(), last_logged(rig.commands));
        QVERIFY2(message.text().contains(u"twice as thick"), qUtf8Printable(message.text()));
        QCOMPARE(rig.number(u"thickness"_s).value(), 3.0);
        QVERIFY(rig.document.document().model().objects().empty());
        // What was refused is not what the form opens with the next time.
        QVERIFY(!QSettings{}.contains(u"tool/ring_profile/thickness"_s));

        rig.number(u"thickness"_s).setValue(2.0);
        rig.create();
        QVERIFY(!rig.tool.is_open());
        QCOMPARE(closed.size(), 1);
        QCOMPARE(rig.document.document().model().objects().size(), 1U);
    }

    // A line typed while the form is open neither closes it nor speaks in it.
    void a_typed_line_leaves_the_form() {
        Rig rig;
        rig.tool.open_form("ring rail");
        rig.commands.run(u"box 1 1 1"_s);
        QVERIFY(rig.tool.is_open());
        rig.commands.run(u"no such command"_s);
        QVERIFY(rig.tool.is_open());
        QVERIFY(child<QLabel>(rig.tool, u"tool_message"_s).isHidden());
        // Nor does one that waits as Create is pressed: it is cancelled, and
        // the form hears of its own line.
        rig.commands.run(u"box"_s);
        QVERIFY(rig.commands.waiting());
        rig.create();
        QVERIFY(!rig.commands.waiting());
        QVERIFY(!rig.tool.is_open());
        QCOMPARE(rig.document.document().model().objects().size(), 2U);
    }

    // The values of the last one made are the first of the next, in another
    // panel too; each command has its own.
    void values_are_kept() {
        {
            Rig rig;
            rig.tool.open_form("ring shank");
            choose(rig.list(u"scale"_s), u"uk"_s);
            choose(rig.list(u"size"_s), u"P1/2"_s);
            choose(rig.list(u"kind"_s), u"court"_s);
            rig.number(u"width"_s).setValue(4.5);
            rig.top().click();
            rig.number(u"top_thickness"_s).setValue(1.5);
            rig.create();
            QVERIFY(!rig.tool.is_open());
        }
        Rig rig;
        rig.tool.open_form("ring rail");
        QCOMPARE(rig.list(u"scale"_s).currentData().toString(), u"us"_s);
        rig.tool.open_form("ring shank");
        QVERIFY(rig.top().isChecked());
        // Closed without making one, it keeps nothing.
        rig.number(u"width"_s).setValue(9.0);
        rig.tool.close_form();
        rig.tool.open_form("ring shank");
        rig.create();
        QCOMPARE(rig.run_lines(), QStringList{u"ring shank uk P1/2 court 4.5 1.8 2 1.5"_s});
        // Without the tick, the top keeps what it had.
        rig.tool.open_form("ring shank");
        rig.top().click();
        rig.create();
        QCOMPARE(rig.run_lines().last(), u"ring shank uk P1/2 court 4.5 1.8"_s);
        rig.tool.open_form("ring shank");
        QVERIFY(!rig.top().isChecked());
        QCOMPARE(rig.number(u"top_thickness"_s).value(), 1.5);
    }

    // Settings that no form writes are not used: the first values are.
    void unusable_values_are_let_go() {
        QSettings settings;
        settings.setValue(u"tool/ring_shank/scale"_s, u"iso"_s);
        settings.setValue(u"tool/ring_shank/size"_s, u"N1/2"_s);
        settings.setValue(u"tool/ring_shank/kind"_s, u"square"_s);
        settings.setValue(u"tool/ring_shank/width"_s, u"200"_s);
        settings.setValue(u"tool/ring_shank/thickness"_s, u"nan"_s);
        settings.sync();
        Rig rig;
        rig.tool.open_form("ring shank");
        rig.create();
        QCOMPARE(rig.run_lines(), QStringList{u"ring shank iso 54 comfort 3 1.8"_s});
    }

    // No button that opens a form is dead with nothing selected: the form
    // says what to pick. A form without fields asks for that alone.
    void a_form_opens_with_nothing_selected() {
        Rig rig;
        for (const CommandForm& form : command_forms()) {
            const QAction* const action = rig.actions.action(form.command);
            QVERIFY(action != nullptr);
            QVERIFY2(action->isEnabled(), qPrintable(action->text()));
            rig.tool.open_form(form.command);
            QCOMPARE(rig.button(u"create"_s).isEnabled(), form.slots.empty());
        }
        rig.tool.open_form("cut gems");
        QCOMPARE(rig.slot(0), u"Click one"_s);
        QCOMPARE(rig.slot(1), u"Click one or more"_s);
        QTest::keyClick(&rig.tool, Qt::Key_Return);
        QVERIFY(rig.tool.is_open());
        QVERIFY(rig.run_lines().isEmpty());
    }

    // Plain clicks fill the slots, whichever is picked first, and the
    // selection is what they hold in the order the command takes.
    void clicks_fill_the_slots() {
        Rig rig;
        const auto box = rig.add(u"box 10 10 10"_s);
        const auto other = rig.add(u"sphere 20,0,0 3"_s);
        const auto line = rig.add(u"line 0,0,0 5,5,5"_s);
        const auto gem = rig.add_gem(u"2"_s, 5);
        const auto second = rig.add_gem(u"3"_s, 15);
        rig.tool.open_form("cut gems");
        const auto pick = [&rig](geometry::ObjectId id, SelectMode mode = SelectMode::Replace) {
            return rig.tool.take_pick(id, mode);
        };
        QVERIFY(pick(gem));
        QCOMPARE(rig.selected(), std::vector{gem});
        QCOMPARE(rig.slot(0), u"Click one"_s);
        QVERIFY(rig.slot(1).startsWith(u"Round 2.00 mm"));
        QVERIFY(!rig.button(u"create"_s).isEnabled());
        QVERIFY(pick(box));
        QCOMPARE(rig.selected(), (std::vector{box, gem}));
        QCOMPARE(rig.slot(0), u"Box"_s);
        QVERIFY(rig.button(u"create"_s).isEnabled());
        QVERIFY(pick(second, SelectMode::Add));
        QCOMPARE(rig.selected(), (std::vector{box, gem, second}));
        QCOMPARE(rig.slot(1), u"2 picked"_s);
        QCOMPARE(rig.message(), QString{});

        // A curve goes nowhere, a gem picked already stays, and a click on
        // nothing lets nothing go: each but the last is said.
        QVERIFY(pick(line));
        QCOMPARE(rig.message(), u"'Line' does not go here: click a gem"_s);
        QVERIFY(pick(gem));
        QVERIFY2(rig.message().endsWith(u"is picked already: Ctrl+click lets it go"),
                 qPrintable(rig.message()));
        QVERIFY(rig.tool.take_pick(std::nullopt, SelectMode::Replace));
        QCOMPARE(rig.selected(), (std::vector{box, gem, second}));

        // Another solid takes the place of the first, and keeps its order.
        QVERIFY(pick(other));
        QCOMPARE(rig.selected(), (std::vector{other, gem, second}));
        QCOMPARE(rig.message(), QString{});

        // A click that removes is the selection's, and empties the slot,
        // which is then what a refusal speaks of.
        QVERIFY(!pick(other, SelectMode::Remove));
        rig.document.select(other, SelectMode::Remove);
        QCOMPARE(rig.slot(0), u"Click one"_s);
        QVERIFY(!rig.button(u"create"_s).isEnabled());
        QVERIFY(pick(line));
        QCOMPARE(rig.message(), u"'Line' does not go here: click a solid that is not a gem"_s);
    }

    // With no form open, or one that needs nothing selected, a click is the
    // selection's.
    void a_click_is_the_selections_without_slots() {
        Rig rig;
        const auto box = rig.add(u"box 1 1 1"_s);
        QVERIFY(!rig.tool.take_pick(box, SelectMode::Replace));
        rig.tool.open_form("ring shank");
        QVERIFY(!rig.tool.take_pick(box, SelectMode::Replace));
        rig.tool.open_form("cutter");
        QVERIFY(rig.tool.take_pick(box, SelectMode::Replace));
        rig.tool.close_form();
        QVERIFY(!rig.tool.take_pick(box, SelectMode::Replace));
    }

    // What is selected before the button fills the slots it suits; the rest
    // is let go, then and whenever the selection changes.
    void a_selection_fills_the_slots() {
        Rig rig;
        const auto gem = rig.add_gem(u"2"_s, 5);
        const auto line = rig.add(u"line 0,0,0 5,5,5"_s);
        const auto box = rig.add(u"box 10 10 10"_s);
        const auto second = rig.add_gem(u"3"_s, 15);
        rig.document.set_selection(std::array{second, line, box, gem});
        rig.tool.open_form("cut gems");
        QCOMPARE(rig.selected(), (std::vector{box, second, gem}));
        QVERIFY(rig.button(u"create"_s).isEnabled());
        rig.tool.open_form("halo");
        QCOMPARE(rig.selected(), std::vector{second});
        rig.tool.open_form("cutter");
        rig.document.select_all();
        QCOMPARE(rig.selected(), (std::vector{second, gem}));
        // One that leaves the design leaves its slot.
        rig.document.set_selection(std::array{second});
        rig.document.undo();
        QCOMPARE(rig.slot(0), u"Click one or more"_s);
        QVERIFY(!rig.button(u"create"_s).isEnabled());
        // Closed, the form lets the selection be.
        rig.tool.close_form();
        rig.document.set_selection(std::array{line, box});
        QCOMPARE(rig.selected(), (std::vector{line, box}));
    }

    // Each form that sets stones runs the line a person would type, and
    // makes the same objects.
    void a_setting_is_the_one_typed_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("line");
        QTest::addColumn<QStringList>("picks");  // As the command takes them.
        const QString box = u"box 10 10 2"_s;
        const QString gem = u"gem"_s;
        QTest::newRow("cutter") << u"cutter"_s << u"cutter"_s << QStringList{gem};
        QTest::newRow("cut gems") << u"cut gems"_s << u"cut gems"_s << QStringList{box, gem};
        QTest::newRow("head") << u"head"_s << u"head"_s << QStringList{gem};
        QTest::newRow("gems along") << u"gems along"_s << u"gems along round 1.5 0.2 diamond 0"_s
                                    << QStringList{box, u"line 1,1,2 4.5,1,2"_s};
        QTest::newRow("pave") << u"pave"_s << u"pave round 1 0.15 diamond"_s
                              << QStringList{box, u"circle 5,5,2 1.3"_s};
    }
    void a_setting_is_the_one_typed() {
        QFETCH(QString, command);
        QFETCH(QString, line);
        QFETCH(QStringList, picks);
        // The objects there are once the job of `run` has ended, by name and
        // volume, everything `picks` says made and selected the wrong way
        // round before it.
        const auto made_by = [&picks](Rig& rig, const auto& run) {
            std::vector<geometry::ObjectId> ids;
            for (const QString& each : picks) {
                ids.push_back(each == u"gem" ? rig.add_gem(u"1"_s, 5) : rig.add(each));
            }
            std::ranges::reverse(ids);
            rig.document.set_selection(ids);
            std::ranges::reverse(ids);
            run(rig, ids);
            if (!rig.document.busy() || !wait_for_job(rig.document)) {
                qFatal("No job was run to its end");
            }
            std::vector<std::pair<std::string, double>> made;
            for (const geometry::Object& object : rig.objects()) {
                made.emplace_back(object.name, geometry::volume(object.shape).value_or(-1.0));
            }
            return made;
        };
        Rig rig;
        const auto by_form = made_by(rig, [&command](Rig& in, const auto& /*ids*/) {
            in.tool.open_form(command.toStdString());
            in.create();
        });
        QCOMPARE(rig.run_lines().last(), line);
        QVERIFY2(!rig.tool.is_open(), qPrintable(rig.message()));
        Rig typed;
        const auto by_line = made_by(typed, [&line](Rig& in, const auto& ids) {
            in.document.set_selection(ids);
            in.commands.run(line);
        });
        QCOMPARE(by_form, by_line);
        QVERIFY(command == u"cut gems" || by_form.size() > static_cast<std::size_t>(picks.size()));
    }

    // A stone's size is what its cut takes: one number for a round, two for
    // an oval, the width following the length in a ratio that typing it sets.
    void a_size_follows_its_cut() {
        Rig rig;
        rig.tool.open_form("gems along");
        QComboBox& cut = rig.list(u"cut"_s);
        DecimalSpinBox& length = rig.number(u"size"_s);
        DecimalSpinBox& width = rig.number(u"size_width"_s);
        const auto label = [&rig, &length] {
            const auto labels = rig.tool.findChildren<QLabel*>();
            const auto found = std::ranges::find(labels, &length, &QLabel::buddy);
            return found == labels.end() ? QString{} : (*found)->text();
        };
        QVERIFY(width.isHidden());
        QCOMPARE(label(), u"Diameter"_s);
        length.setValue(2.9);
        choose(cut, u"oval"_s);
        QVERIFY(!width.isHidden());
        QCOMPARE(label(), u"Length"_s);
        QCOMPARE(length.value(), 2.9);
        QCOMPARE(width.value(), 2.0);  // The oval's standard ratio, 1.45.
        length.setValue(5.8);
        QCOMPARE(width.value(), 4.0);
        // Typed, it makes the ratio, which another length keeps.
        width.setValue(2.9);
        length.setValue(4.0);
        QCOMPARE(width.value(), 2.0);
        // Too short for the ratio, the stone is as narrow as one can be, and
        // the ratio is not forgotten.
        length.setValue(0.6);
        QCOMPARE(width.value(), 0.5);
        length.setValue(4.0);
        QCOMPARE(width.value(), 2.0);
        // Another cut has its own.
        choose(cut, u"marquise"_s);
        width.setValue(3.9);
        choose(cut, u"pear"_s);
        QCOMPARE(width.value(), 2.5);
        choose(cut, u"round-cabochon"_s);
        QVERIFY(width.isHidden());
        QCOMPARE(label(), u"Diameter"_s);
    }

    // Whatever the cut and the length, the field goes from the narrowest to
    // the widest stone `core` makes, and what it says at either end is one.
    void every_size_shown_can_be_made() {
        Rig rig;
        rig.tool.open_form("gems along");
        const CommandForm& form = *form_of("gems along");
        DecimalSpinBox& length = rig.number(u"size"_s);
        DecimalSpinBox& width = rig.number(u"size_width"_s);
        rig.document.set_selection(
            std::array{rig.add(u"box 1 1 1"_s), rig.add(u"line 9,9,9 9,9,9.1"_s)});
        for (const FormChoice& cut : form.fields.front().choices({})) {
            choose(rig.list(u"cut"_s), cut.word);
            for (const double each : {0.5, 0.53, 1.11, 7.0, 29.99, 30.0}) {
                length.setValue(each);
                for (const double end : {width.minimum(), width.maximum()}) {
                    width.setValue(end);
                    // Taken by the command, which only then finds that the
                    // curve is too short for a stone.
                    rig.create();
                    QVERIFY2(rig.document.busy(),
                             qPrintable(rig.run_lines().last() + u": "_s + rig.message()));
                    QVERIFY(wait_for_job(rig.document));
                }
                const auto least = core::gem_widths(
                    core::parse_cut(cut.word.toStdString()).value_or(core::Cut::Oval),
                    core::Millimetres{each});
                QVERIFY(width.minimum() - least.least.value() < 0.01);
            }
        }
        QCOMPARE(rig.objects().size(), 2U);
    }

    // A size is kept as it is typed, width and all, and one its command does
    // not take is not used.
    void a_size_is_kept() {
        QSettings settings;
        settings.setValue(u"tool/gems_along/cut"_s, u"oval"_s);
        settings.setValue(u"tool/gems_along/size"_s, u"7x5"_s);
        settings.setValue(u"tool/pave/cut"_s, u"oval"_s);
        settings.setValue(u"tool/pave/size"_s, u"7x5"_s);  // Pavé stones are 5 mm at most.
        settings.sync();
        Rig rig;
        rig.tool.open_form("gems along");
        QCOMPARE(rig.number(u"size"_s).value(), 7.0);
        QCOMPARE(rig.number(u"size_width"_s).value(), 5.0);
        QVERIFY(!rig.number(u"size_width"_s).isHidden());
        rig.number(u"size"_s).setValue(14.0);
        QCOMPARE(rig.number(u"size_width"_s).value(), 10.0);
        rig.tool.open_form("pave");
        QCOMPARE(rig.number(u"size"_s).value(), 1.0);
        QCOMPARE(rig.number(u"size_width"_s).value(), 0.69);
    }

    // A row of gems wants an object that is no gem and a curve, a pavé a
    // solid and a flat closed curve: anything else is refused by name.
    void a_slot_takes_only_its_kind() {
        Rig rig;
        const auto box = rig.add(u"box 5 5 5"_s);
        const auto line = rig.add(u"line 0,0,5 5,5,5"_s);
        const auto circle = rig.add(u"circle 2,2,5 1"_s);
        const auto gem = rig.add_gem(u"1"_s, 20);
        rig.document.set_selection(std::array{line});
        rig.commands.run(u"extrude 0,0,3"_s);
        const auto wall = rig.objects().back().id;  // A surface.
        rig.document.select_none();
        const auto refused = [&rig](geometry::ObjectId id) {
            const std::vector<geometry::ObjectId> before = rig.selected();
            rig.tool.take_pick(id, SelectMode::Replace);
            return rig.selected() == before ? rig.message() : QString{};
        };
        rig.tool.open_form("gems along");
        QVERIFY(refused(gem).endsWith(u"click a solid or a surface, not a gem"));
        QCOMPARE(refused(wall), QString{});
        QCOMPARE(refused(box), QString{});  // In the wall's place.
        QCOMPARE(rig.selected(), std::vector{box});
        QVERIFY(refused(gem).endsWith(u"does not go here: click a curve"));
        QCOMPARE(refused(line), QString{});
        rig.tool.close_form();
        rig.document.select_none();
        rig.tool.open_form("pave");
        QVERIFY(refused(wall).endsWith(u"click a solid that is not a gem"));
        QCOMPARE(refused(box), QString{});
        QVERIFY(refused(line).endsWith(u"click a closed curve that lies flat"));
        QCOMPARE(refused(circle), QString{});
        QCOMPARE(rig.selected(), (std::vector{box, circle}));
    }

    // A head's prongs are the stone's own until they are chosen, and its wire
    // the prongs' until that is too: each box shows what it opens.
    void a_head_takes_what_is_ticked() {
        Rig rig;
        rig.document.set_selection(std::array{rig.add_gem(u"2"_s, 0)});
        rig.tool.open_form("head");
        auto& prongs = child<QCheckBox>(rig.tool, u"tool_prongs_on"_s);
        auto& wire = child<QCheckBox>(rig.tool, u"tool_wire_on"_s);
        QVERIFY(wire.isHidden());
        QVERIFY(rig.number(u"prongs"_s).isHidden());
        prongs.click();
        QVERIFY(!wire.isHidden());
        QVERIFY(!rig.number(u"prongs"_s).isHidden());
        QVERIFY(rig.number(u"wire"_s).isHidden());
        rig.number(u"prongs"_s).setValue(3);
        wire.click();
        QVERIFY(!rig.number(u"wire"_s).isHidden());
        rig.create();
        QVERIFY(wait_for_job(rig.document));
        QCOMPARE(rig.run_lines().last(), u"head 3 0.8"_s);
        QVERIFY(!rig.tool.is_open());
        // Without the first box, neither is said, and the second is kept.
        rig.tool.open_form("head");
        child<QCheckBox>(rig.tool, u"tool_prongs_on"_s).click();
        QVERIFY(child<QCheckBox>(rig.tool, u"tool_wire_on"_s).isHidden());
        QVERIFY(rig.number(u"wire"_s).isHidden());
        rig.create();
        QVERIFY(wait_for_job(rig.document));
        QCOMPARE(rig.run_lines().last(), u"head"_s);
        rig.tool.open_form("head");
        child<QCheckBox>(rig.tool, u"tool_prongs_on"_s).click();
        QVERIFY(child<QCheckBox>(rig.tool, u"tool_wire_on"_s).isChecked());
    }

    // While its job runs the form has Stop in the place of Create, which
    // leaves the design as it was and the form as filled in; another command
    // run meanwhile is not taken for its own.
    void stop_ends_the_job() {
        Rig rig;
        const auto small = rig.add_gem(u"1"_s, 20);
        rig.document.set_selection(std::array{rig.add_gem(u"6.5"_s, 0)});
        rig.tool.open_form("halo");
        rig.number(u"gap"_s).setValue(0.1);
        QVERIFY(rig.button(u"end"_s).isHidden());
        rig.create();
        QCOMPARE(rig.run_lines().last(), u"halo 1.3 0.1"_s);
        QVERIFY(rig.document.busy());
        QVERIFY(rig.button(u"create"_s).isHidden());
        QCOMPARE(rig.button(u"end"_s).text(), u"Stop"_s);
        QVERIFY(!rig.button(u"end"_s).isHidden());
        QVERIFY(!rig.number(u"size"_s).isEnabled());
        QCOMPARE(rig.message(), u"Halo…"_s);
        rig.commands.run(u"zoom extents"_s);
        rig.commands.run(u"box 1 1 1"_s);  // Refused: busy.
        QVERIFY(rig.tool.is_open());
        QVERIFY(rig.button(u"create"_s).isHidden());
        // Nor do clicks change what it is made about, or what it says.
        const std::vector<geometry::ObjectId> picked = rig.selected();
        QVERIFY(rig.tool.take_pick(small, SelectMode::Replace));
        QVERIFY(rig.tool.take_pick(picked.front(), SelectMode::Remove));
        QCOMPARE(rig.selected(), picked);
        QCOMPARE(rig.message(), u"Halo…"_s);

        rig.button(u"end"_s).click();
        QVERIFY(wait_for_job(rig.document));
        QVERIFY(rig.tool.is_open());
        QCOMPARE(rig.objects().size(), 2U);
        QCOMPARE(rig.message(), u"Cancelled"_s);
        QVERIFY(!rig.button(u"create"_s).isHidden());
        QVERIFY(rig.button(u"end"_s).isHidden());
        QVERIFY(rig.number(u"size"_s).isEnabled());
        QCOMPARE(rig.number(u"gap"_s).value(), 0.1);
        QVERIFY2(rig.slot(0).startsWith(u"Round 6.50"), qPrintable(rig.slot(0)));
        // And one can be made after all: about the small one, which is quick.
        QVERIFY(rig.tool.take_pick(small, SelectMode::Replace));
        QCOMPARE(rig.message(), QString{});
        rig.create();
        // A second Enter is neither Create again nor Stop: the job lands.
        QTest::keyClick(&rig.tool, Qt::Key_Return);
        QVERIFY(wait_for_job(rig.document));
        QVERIFY2(!rig.tool.is_open(), qPrintable(rig.message()));
        QVERIFY(rig.objects().size() > 5U);
        QCOMPARE(rig.run_lines().count(u"halo 1.3 0.1"_s), 2);
    }

    // Place has the command wait for clicks on surfaces: the panel says how
    // many are set, and why one was not; Done keeps them and closes the form.
    void gems_are_placed_by_clicks() {
        Rig rig;
        rig.add(u"box 10 10 2"_s);
        rig.tool.open_form("gem");
        QCOMPARE(rig.button(u"create"_s).text(), u"Place"_s);
        rig.number(u"size"_s).setValue(1.5);
        rig.number(u"depth"_s).setValue(-0.25);
        rig.number(u"angle"_s).setValue(30.0);
        rig.create();
        QVERIFY(rig.commands.waiting());
        QCOMPARE(rig.run_lines().last(), u"gem round 1.5 diamond -0.25 30"_s);
        QCOMPARE(rig.message(), u"Click a surface to place one"_s);
        QCOMPARE(rig.button(u"end"_s).text(), u"Done"_s);
        QVERIFY(!rig.button(u"end"_s).isHidden());
        QVERIFY(rig.button(u"create"_s).isHidden());
        QVERIFY(!rig.number(u"size"_s).isEnabled());
        QVERIFY(rig.commands.take_click(click_from_above(3.0F, 3.0F)));
        QCOMPARE(rig.message(), u"1 placed"_s);
        QVERIFY(rig.commands.take_click(click_from_above(50.0F, 50.0F)));
        QVERIFY2(rig.message().startsWith(u"No surface is there"), qPrintable(rig.message()));
        QVERIFY(rig.commands.take_click(click_from_above(7.0F, 7.0F)));
        QCOMPARE(rig.message(), u"2 placed"_s);
        QTest::keyClick(&rig.tool, Qt::Key_Return);
        QVERIFY(!rig.commands.waiting());
        QVERIFY(!rig.tool.is_open());
        QCOMPARE(rig.objects().size(), 3U);
        const auto* const gem = std::get_if<core::Gem>(&rig.objects().back().role);
        QVERIFY(gem != nullptr);
        QCOMPARE(gem->size().length().value(), 1.5);
        QCOMPARE(gem->frame().origin().z, 2.25);
        QCOMPARE(QSettings{}.value(u"tool/gem/size"_s).toString(), u"1.5"_s);
    }

    // With none placed Done leaves the form open; closing it ends the wait
    // and keeps what was placed, and so does another line, whose outcome is
    // not taken for the gems'.
    void placing_ends_with_the_form() {
        Rig rig;
        rig.add(u"box 10 10 2"_s);
        rig.tool.open_form("gem");
        rig.create();
        rig.button(u"end"_s).click();
        QVERIFY(!rig.commands.waiting());
        QVERIFY(rig.tool.is_open());
        QCOMPARE(rig.message(), u"Finished: 0 placed"_s);
        QVERIFY(rig.number(u"size"_s).isEnabled());

        QSignalSpy closed(&rig.tool, &ToolPanel::closed);
        rig.create();
        QVERIFY(rig.commands.take_click(click_from_above(5.0F, 5.0F)));
        rig.button(u"close"_s).click();
        QVERIFY(!rig.commands.waiting());
        QVERIFY(!rig.tool.is_open());
        QCOMPARE(closed.size(), 1);
        QCOMPARE(rig.objects().size(), 2U);
        QVERIFY(QSettings{}.contains(u"tool/gem/cut"_s));

        // Nothing placed, closing it closes it all the same.
        rig.tool.open_form("gem");
        rig.create();
        rig.tool.close_form();
        QVERIFY(!rig.commands.waiting());
        QVERIFY(!rig.tool.is_open());
        QCOMPARE(closed.size(), 2);

        rig.tool.open_form("gem");
        rig.create();
        rig.commands.run(u"box 1 1 1"_s);
        QVERIFY(rig.tool.is_open());
        QCOMPARE(rig.message(), u"Finished: 0 placed"_s);
        // Undone meanwhile, the design is not what the wait began on.
        rig.create();
        rig.document.undo();
        QVERIFY(rig.tool.is_open());
        QCOMPARE(rig.message(), u"Cancelled: the document changed"_s);
        QVERIFY(!rig.button(u"create"_s).isHidden());
        // One typed is not the form's.
        rig.commands.run(u"gem round 1"_s);
        QVERIFY(rig.commands.take_click(click_from_above(2.0F, 2.0F)));
        rig.commands.escape();
        QVERIFY(rig.tool.is_open());
        QCOMPARE(rig.message(), u"Cancelled: the document changed"_s);
    }

    // Closed while its job runs, the job goes on, and what comes of it is no
    // other form's.
    void a_form_closed_leaves_its_job() {
        Rig rig;
        rig.document.set_selection(std::array{rig.add_gem(u"2"_s, 0)});
        rig.tool.open_form("cutter");
        rig.create();
        QVERIFY(rig.document.busy());
        rig.button(u"close"_s).click();
        QVERIFY(!rig.tool.is_open());
        rig.tool.open_form("halo");
        QVERIFY(rig.button(u"end"_s).isHidden());
        // Refused as a typed one is, and nothing lost.
        rig.create();
        QVERIFY2(rig.message().startsWith(u"Busy: Cutters"), qPrintable(rig.message()));
        QVERIFY(rig.tool.is_open());
        QVERIFY(wait_for_job(rig.document));
        QCOMPARE(rig.objects().size(), 2U);
        QVERIFY(rig.tool.is_open());
        QVERIFY(!rig.button(u"create"_s).isHidden());
    }

    // The wheel, turned to scroll past, changes no field.
    void the_wheel_changes_nothing() {
        Rig rig;
        rig.tool.open_form("ring shank");
        rig.tool.resize(300, 400);
        rig.tool.show();
        QVERIFY(QTest::qWaitForWindowExposed(&rig.tool));
        for (QWidget* const field : {static_cast<QWidget*>(&rig.list(u"size"_s)),
                                     static_cast<QWidget*>(&rig.number(u"width"_s))}) {
            const QPoint at = field->rect().center();
            QWheelEvent wheel(QPointF(at), QPointF(field->mapToGlobal(at)), {}, QPoint(0, -120),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(field, &wheel);
        }
        QCOMPARE(rig.list(u"size"_s).currentData().toString(), u"7"_s);
        QCOMPARE(rig.number(u"width"_s).value(), 3.0);
    }

    // In a window: the button opens the form where the properties are, with
    // the focus in its first field and nothing run; made, the properties are
    // back and the command line has the focus.
    void a_button_opens_its_form() {
        Shown shown;
        QVERIFY(shown.open());
        QVERIFY(shown.properties.isVisible());
        QVERIFY(!shown.tool.isVisible());
        shown.commands.run(u"box"_s);
        QVERIFY(shown.commands.waiting());
        shown.press(u"cmd_ring_shank"_s);
        QVERIFY(!shown.commands.waiting());
        QCOMPARE(last_logged(shown.commands), u"Cancelled"_s);
        QVERIFY(shown.tool.isVisible());
        QVERIFY(!shown.properties.isVisible());
        QCOMPARE(QApplication::focusWidget(), &child<QComboBox>(shown.tool, u"tool_scale"_s));

        // Pressed again, it keeps what was filled in; another button's form
        // takes its place.
        auto& width = child<DecimalSpinBox>(shown.tool, u"tool_width"_s);
        width.setValue(5.0);
        shown.press(u"cmd_ring_shank"_s);
        QCOMPARE(width.value(), 5.0);
        shown.press(u"cmd_ring_profile"_s);
        QCOMPARE(child<QToolButton>(shown.tool, u"tool_heading"_s).text(), u"Ring Profile"_s);

        // Enter in a field makes it, with a comma typed for the point.
        auto& thickness = child<DecimalSpinBox>(shown.tool, u"tool_thickness"_s);
        thickness.setFocus();
        thickness.selectAll();
        QTest::keyClicks(&thickness, u"2,5"_s);
        QTest::keyClick(&thickness, Qt::Key_Return);
        QCOMPARE(shown.document.document().model().objects().size(), 1U);
        QCOMPARE(last_logged(shown.commands), u"Added a comfort profile, 3 × 2.5 mm"_s);
        QVERIFY(!shown.tool.isVisible());
        QVERIFY(shown.properties.isVisible());
        QCOMPARE(QApplication::focusWidget(),
                 &child<QLineEdit>(shown.commands, u"command_input"_s));

        // Enter on Close closes it and makes nothing.
        shown.press(u"cmd_ring_rail"_s);
        auto& close = child<QPushButton>(shown.tool, u"tool_close"_s);
        close.setFocus();
        QTest::keyClick(&close, Qt::Key_Return);
        QVERIFY(!shown.tool.is_open());
        QCOMPARE(shown.document.document().model().objects().size(), 1U);
    }

    // In a window: Place, two clicks in a view and Enter set two gems, and
    // Esc with none set leaves the form, to be closed by the next.
    void gems_are_placed_in_a_window() {
        Shown shown;
        QVERIFY(shown.open());
        shown.commands.run(u"box 10 10 2"_s);
        shown.press(u"cmd_gem"_s);
        child<DecimalSpinBox>(shown.tool, u"tool_size"_s).setValue(1.5);
        const auto place = [&shown] { child<QPushButton>(shown.tool, u"tool_create"_s).click(); };
        const auto click = [&shown](float at) {
            Q_EMIT shown.window.viewports().clicked(click_from_above(at, at), Qt::NoModifier);
        };
        child<QComboBox>(shown.tool, u"tool_cut"_s).setFocus();
        place();
        QCOMPARE(QApplication::focusWidget(), &shown.tool);
        click(3.0F);
        click(7.0F);
        QCOMPARE(shown.document.document().model().objects().size(), 3U);
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        QVERIFY(!shown.tool.is_open());
        QVERIFY(shown.properties.isVisible());

        // Done with none set, Enter is Place again and not Close, which is
        // beside the button that went.
        shown.press(u"cmd_gem"_s);
        place();
        auto& done = child<QPushButton>(shown.tool, u"tool_end"_s);
        done.setFocus();
        QTest::keyClick(&done, Qt::Key_Return);
        QVERIFY(!shown.commands.waiting());
        QVERIFY(shown.tool.is_open());
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        QVERIFY(shown.tool.is_open());
        QVERIFY(shown.commands.waiting());

        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
        QVERIFY(!shown.commands.waiting());
        QVERIFY(shown.tool.is_open());
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
        QVERIFY(!shown.tool.is_open());
    }

    // In a window, with a form that has slots open, a click in a view fills
    // one and a double-click takes that back; with none open a click selects
    // as ever. Made, the command line has the focus again.
    void a_click_in_a_view_fills_a_slot() {
        Shown shown;
        QVERIFY(shown.open());
        shown.commands.run(u"box 10 10 1"_s);
        const auto box = shown.document.document().model().objects().front().id;
        for (const QString& at : {u"5,5,5"_s, u"-5,-5,5"_s}) {
            shown.commands.run(u"gem round 2"_s);
            type_line(shown.commands, at);
            shown.commands.escape();
        }
        const auto ids = [&shown] {
            const auto held = shown.document.selection().ids();
            return std::vector<geometry::ObjectId>{held.begin(), held.end()};
        };
        const auto click = [&shown](float x, float y) {
            Q_EMIT shown.window.viewports().clicked(click_from_above(x, y), Qt::NoModifier);
        };
        const auto objects = shown.document.document().model().objects();
        const geometry::ObjectId gem = objects[1].id;
        const geometry::ObjectId second = objects[2].id;
        click(2.0F, 2.0F);
        QCOMPARE(ids(), std::vector{box});
        shown.press(u"cmd_cutter"_s);
        QVERIFY(ids().empty());
        QCOMPARE(QApplication::focusWidget(), &shown.tool);
        click(5.0F, 5.0F);
        click(2.0F, 2.0F);  // The box: refused.
        click(-5.0F, -5.0F);
        QCOMPARE(ids(), (std::vector{gem, second}));
        Q_EMIT shown.window.viewports().click_withdrawn();
        QCOMPARE(ids(), std::vector{gem});
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        QVERIFY(shown.document.busy());
        QVERIFY(wait_for_job(shown.document));
        QVERIFY(!shown.tool.is_open());
        QCOMPARE(last_logged(shown.commands), u"Added 1 cutter"_s);
        QCOMPARE(QApplication::focusWidget(),
                 &child<QLineEdit>(shown.commands, u"command_input"_s));
        click(-5.0F, -5.0F);
        QCOMPARE(ids(), std::vector{second});
    }

    // With the Properties dock closed, the button opens it; and typed, the
    // same command still asks for its arguments one at a time.
    void a_closed_dock_opens_for_the_form() {
        Shown shown;
        QVERIFY(shown.open());
        auto* const dock = shown.window.findChild<Shown::DockWidget*>(u"properties"_s);
        QVERIFY(dock != nullptr);
        dock->forceClose();
        QVERIFY(!dock->isOpen());
        shown.press(u"cmd_ring_rail"_s);
        QVERIFY(dock->isOpen());
        QTRY_VERIFY(shown.tool.isVisible());
        QTRY_COMPARE(QApplication::focusWidget(), &child<QComboBox>(shown.tool, u"tool_scale"_s));
        type_line(shown.commands, u"ring rail"_s);
        QVERIFY(shown.commands.waiting());
        QCOMPARE(last_logged(shown.commands), u"Scale:"_s);
    }

    // The form closes with its dock: it would go on taking the clicks in the
    // views with nothing on the screen to say so. Behind another dock's tab,
    // or floated, it stays.
    void a_form_closes_with_its_dock() {
        Shown shown;
        QVERIFY(shown.open());
        auto* const dock = shown.window.findChild<Shown::DockWidget*>(u"properties"_s);
        QVERIFY(dock != nullptr);
        shown.commands.run(u"box 10 10 2"_s);
        shown.press(u"cmd_cutter"_s);
        dock->setFloating(true);
        QTest::qWait(50);
        QVERIFY(shown.tool.is_open());
        dock->setFloating(false);
        QTest::qWait(50);
        QVERIFY(shown.tool.is_open());
        auto* const layers = shown.window.findChild<Shown::DockWidget*>(u"layers"_s);
        QVERIFY(layers != nullptr);
        dock->addDockWidgetAsTab(layers);
        layers->setAsCurrentTab();
        QTest::qWait(50);
        QVERIFY(!shown.tool.isVisible());
        QVERIFY(shown.tool.is_open());

        dock->close();
        QVERIFY(!shown.tool.is_open());
        Q_EMIT shown.window.viewports().clicked(click_from_above(5.0F, 5.0F), Qt::NoModifier);
        QCOMPARE(shown.document.selection().ids().size(), 1U);
        // Opened again, the dock has the properties.
        dock->open();
        QTRY_VERIFY(shown.properties.isVisible());
        // A wait for clicks ends with it too, and keeps what it placed.
        shown.press(u"cmd_gem"_s);
        child<QPushButton>(shown.tool, u"tool_create"_s).click();
        QVERIFY(shown.commands.waiting());
        dock->close();
        QVERIFY(!shown.commands.waiting());
        QVERIFY(!shown.tool.is_open());
        // And the window goes in good order with a form in the middle of it.
        shown.press(u"cmd_gem"_s);
        child<QPushButton>(shown.tool, u"tool_create"_s).click();
        QVERIFY(shown.commands.waiting());
    }

    // Esc ends one thing at a time: the command that waits, the job, the
    // form, the selection.
    void escape_closes_the_form_in_its_turn() {
        Shown shown;
        QVERIFY(shown.open());
        shown.commands.run(u"box 1 1 1"_s);
        shown.document.select_all();
        shown.press(u"cmd_ring_shank"_s);
        shown.commands.run(u"box"_s);
        QVERIFY(shown.commands.waiting());
        QWidget& field = child<QComboBox>(shown.tool, u"tool_scale"_s);
        const auto escape = [&field] {
            field.setFocus();
            QTest::keyClick(&field, Qt::Key_Escape);
        };
        escape();
        QVERIFY(!shown.commands.waiting());
        QVERIFY(shown.tool.is_open());

        const auto until_stopped = [](std::span<const JobInput> /*inputs*/,
                                      const geometry::Interrupt& interrupt)
            -> std::expected<Landing, geometry::GeometryError> {
            while (!interrupt.stopped()) {
                std::this_thread::yield();
            }
            return std::unexpected(
                geometry::GeometryError{.kind = geometry::GeometryErrorKind::Cancelled,
                                        .message = core::Message::verbatim("stopped")});
        };
        QVERIFY(shown.document.jobs().start(u"Waiting"_s, {}, until_stopped));
        escape();
        QVERIFY(wait_for_job(shown.document));
        QVERIFY(shown.tool.is_open());
        QCOMPARE(shown.document.selection().ids().size(), 1U);

        escape();
        QVERIFY(!shown.tool.is_open());
        QCOMPARE(shown.document.selection().ids().size(), 1U);
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
        QVERIFY(shown.document.selection().ids().empty());
    }
};

}  // namespace

std::unique_ptr<QObject> make_tool_panel_tests() { return std::make_unique<ToolPanelTest>(); }

}  // namespace lilivy::ui::test

#include "tool_panel_test.moc"
