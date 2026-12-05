# lilivy_ui: the Qt layer — the main window, its docks, and (later) the
# viewports and tools. It depends on geometry and core, never the reverse.

# The header is listed so that AUTOMOC finds its Q_OBJECT: AUTOMOC looks for
# a header beside each source, and ours live under include/.
add_library(lilivy_ui STATIC
    include/lilivy/ui/main_window.hpp
    include/lilivy/ui/make_child.hpp
    src/main_window.cpp)
add_library(lilivy::ui ALIAS lilivy_ui)

set_target_properties(lilivy_ui PROPERTIES AUTOMOC ON)

target_include_directories(lilivy_ui PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

# Qt's `signals`, `slots` and `emit` are plain-word macros that collide with
# other libraries and our own names; Q_SIGNALS, Q_SLOTS and Q_EMIT instead.
target_compile_definitions(lilivy_ui PUBLIC QT_NO_KEYWORDS)

target_link_libraries(lilivy_ui
    PUBLIC lilivy::geometry Qt6::Widgets Qt6::OpenGLWidgets KDAB::kddockwidgets)

target_compile_features(lilivy_ui PUBLIC cxx_std_23)
lilivy_set_warnings(lilivy_ui)
