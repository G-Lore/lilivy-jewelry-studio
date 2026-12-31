# lilivy_ui: the Qt layer — the main window, its docks, the viewports and
# (later) the tools. It depends on geometry and core, never the reverse.

# The headers are listed so that AUTOMOC finds their Q_OBJECT: AUTOMOC looks
# for a header beside each source, and ours live under include/.
add_library(lilivy_ui STATIC
    include/lilivy/ui/alloy_title.hpp
    include/lilivy/ui/batch_panel.hpp
    include/lilivy/ui/blender.hpp
    include/lilivy/ui/command_actions.hpp
    include/lilivy/ui/command_catalogue.hpp
    include/lilivy/ui/command_form.hpp
    include/lilivy/ui/command_panel.hpp
    include/lilivy/ui/decimal_spin_box.hpp
    include/lilivy/ui/document_controller.hpp
    include/lilivy/ui/form_slots.hpp
    include/lilivy/ui/gem_titles.hpp
    include/lilivy/ui/geometry_jobs.hpp
    include/lilivy/ui/file_path.hpp
    include/lilivy/ui/gumball.hpp
    include/lilivy/ui/icons.hpp
    include/lilivy/ui/interchange.hpp
    include/lilivy/ui/language.hpp
    include/lilivy/ui/layer_colours.hpp
    include/lilivy/ui/layers_panel.hpp
    include/lilivy/ui/main_window.hpp
    include/lilivy/ui/make_child.hpp
    include/lilivy/ui/osnap.hpp
    include/lilivy/ui/panel_text.hpp
    include/lilivy/ui/placement.hpp
    include/lilivy/ui/properties_panel.hpp
    include/lilivy/ui/quick_commands_panel.hpp
    include/lilivy/ui/recent_commands_panel.hpp
    include/lilivy/ui/render_batch.hpp
    include/lilivy/ui/render_order.hpp
    include/lilivy/ui/render_panel.hpp
    include/lilivy/ui/render_run.hpp
    include/lilivy/ui/render_studio.hpp
    include/lilivy/ui/ribbon.hpp
    include/lilivy/ui/scrolling_panel.hpp
    include/lilivy/ui/selection.hpp
    include/lilivy/ui/standard_layers.hpp
    include/lilivy/ui/status_toggles.hpp
    include/lilivy/ui/studio_settings.hpp
    include/lilivy/ui/system_frames.hpp
    include/lilivy/ui/view_area.hpp
    include/lilivy/ui/theme.hpp
    include/lilivy/ui/title_bar.hpp
    include/lilivy/ui/tool_panel.hpp
    include/lilivy/ui/viewport.hpp
    include/lilivy/ui/viewport_grid.hpp
    include/lilivy/ui/window_frame.hpp
    include/lilivy/ui/window_grip.hpp
    src/alloy_title.cpp
    src/batch_panel.cpp
    src/blender.cpp
    src/command_actions.cpp
    src/command_catalogue.cpp
    src/command_form.cpp
    src/command_panel.cpp
    src/command_panel_internal.hpp
    src/command_pave.cpp
    src/command_prompts.cpp
    src/command_render.cpp
    src/command_rings.cpp
    src/decimal_spin_box.cpp
    src/dock_views.cpp
    src/dock_views.hpp
    src/document_controller.cpp
    src/file_path.cpp
    src/form_slots.cpp
    src/gem_titles.cpp
    src/geometry_jobs.cpp
    src/gumball.cpp
    src/icons.cpp
    src/interchange.cpp
    src/language.cpp
    src/layer_colours.cpp
    src/layers_panel.cpp
    src/osnap.cpp
    src/panel_text.cpp
    src/placement.cpp
    src/process_group.cpp
    src/process_group.hpp
    src/properties_panel.cpp
    src/quick_commands_panel.cpp
    src/recent_commands_panel.cpp
    src/render_batch.cpp
    src/render_order.cpp
    src/render_panel.cpp
    src/render_run.cpp
    src/render_studio.cpp
    src/ribbon.cpp
    src/main_window.cpp
    src/scrolling_panel.cpp
    src/selection.cpp
    src/standard_layers.cpp
    src/staged_file.cpp
    src/staged_file.hpp
    src/status_toggles.cpp
    src/studio_settings.cpp
    src/system_frames.cpp
    src/view_area.cpp
    src/theme.cpp
    src/theme_colours.hpp
    src/title_bar.cpp
    src/tool_panel.cpp
    src/viewport.cpp
    src/viewport_grid.cpp
    src/window_frame.cpp
    src/window_frame_native.hpp
    src/window_frame_win.cpp
    src/window_grip.cpp)
add_library(lilivy::ui ALIAS lilivy_ui)

set_target_properties(lilivy_ui PROPERTIES AUTOMOC ON)

# The viewport's shaders, compiled into the library as Qt resources under
# :/lilivy/shaders/. For a static library, Qt links the resources' object
# files into whatever links the library, so no Q_INIT_RESOURCE is needed.
qt_add_resources(lilivy_ui "shaders"
    PREFIX "/lilivy/shaders"
    BASE shaders
    FILES
        shaders/edge.frag
        shaders/mesh.vert
        shaders/shaded.frag)

# The icons (ADR017), under :/lilivy/icons/: our own drawings, which
# IconSet renders and tints. One file per icon, named as the code asks for it.
qt_add_resources(lilivy_ui "icons"
    PREFIX "/lilivy/icons"
    BASE icons
    FILES
        icons/add.svg
        icons/arc.svg
        icons/batch.svg
        icons/box.svg
        icons/chamfer.svg
        icons/chevron-down.svg
        icons/circle.svg
        icons/cone.svg
        icons/curve.svg
        icons/cut-gems.svg
        icons/cutter.svg
        icons/cylinder.svg
        icons/delete.svg
        icons/difference.svg
        icons/dock-close.svg
        icons/dock-float.svg
        icons/extrude.svg
        icons/fillet.svg
        icons/gem.svg
        icons/gems-along.svg
        icons/halo.svg
        icons/head.svg
        icons/intersection.svg
        icons/layer-current.svg
        icons/layer-hidden.svg
        icons/layer-locked.svg
        icons/layer-unlocked.svg
        icons/layer-visible.svg
        icons/line.svg
        icons/loft.svg
        icons/metal.svg
        icons/pave.svg
        icons/move.svg
        icons/polyline.svg
        icons/rectangle.svg
        icons/redo.svg
        icons/remove.svg
        icons/render.svg
        icons/revolve.svg
        icons/ring-profile.svg
        icons/ring-rail.svg
        icons/ring-shank.svg
        icons/rotate.svg
        icons/scale.svg
        icons/select-all.svg
        icons/select-none.svg
        icons/sphere.svg
        icons/sweep-one.svg
        icons/sweep-two.svg
        icons/torus.svg
        icons/turntable.svg
        icons/undo.svg
        icons/union.svg
        icons/view-four.svg
        icons/view-front.svg
        icons/view-perspective.svg
        icons/view-right.svg
        icons/view-top.svg
        icons/window-maximise.svg
        icons/window-minimise.svg
        icons/window-restore.svg
        icons/zoom-extents.svg)

# The translations (ADR031), under :/lilivy/translations/, two files per
# language: `lilivy_<key>.ts`, kept by lupdate (scripts/check-translations.sh),
# and `qt_<key>.ts`, by hand.
qt_add_resources(lilivy_ui "translations"
    PREFIX "/lilivy/translations"
    BASE translations
    FILES
        translations/lilivy_es.ts
        translations/lilivy_fr.ts
        translations/lilivy_pt_BR.ts
        translations/lilivy_pt_PT.ts
        translations/qt_es.ts
        translations/qt_fr.ts
        translations/qt_pt_BR.ts
        translations/qt_pt_PT.ts)

# The application's own icon (docs/brand/README.md), under :/lilivy/brand/.
qt_add_resources(lilivy_ui "brand"
    PREFIX "/lilivy/brand"
    BASE ${PROJECT_SOURCE_DIR}/docs/brand
    FILES
        ${PROJECT_SOURCE_DIR}/docs/brand/app-icon.svg
        ${PROJECT_SOURCE_DIR}/docs/brand/icon-small.svg)

# The script Blender runs (ADR028), under :/lilivy/scripts/: RenderRun writes
# it beside each scene. It lives in the render layer, which has no Qt.
qt_add_resources(lilivy_ui "scripts"
    PREFIX "/lilivy/scripts"
    BASE ${PROJECT_SOURCE_DIR}/src/render/scripts
    FILES
        ${PROJECT_SOURCE_DIR}/src/render/scripts/render_scene.py)

target_include_directories(lilivy_ui PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

# Qt's `signals`, `slots` and `emit` are plain-word macros that collide with
# other libraries and our own names; Q_SIGNALS, Q_SLOTS and Q_EMIT instead.
target_compile_definitions(lilivy_ui PUBLIC QT_NO_KEYWORDS)

find_package(Threads REQUIRED)
target_link_libraries(lilivy_ui
    PUBLIC lilivy::geometry lilivy::render Qt6::Widgets Qt6::OpenGLWidgets KDAB::kddockwidgets
    # The icons are rendered from SVG by our own code (ADR017); no header of
    # the library names Qt Svg.
    PRIVATE Qt6::Svg Threads::Threads)
if(WIN32)
    # The colours of the frames Windows draws (window_frame_win.cpp).
    target_link_libraries(lilivy_ui PRIVATE dwmapi)
endif()

target_compile_features(lilivy_ui PUBLIC cxx_std_23)
lilivy_set_warnings(lilivy_ui)
