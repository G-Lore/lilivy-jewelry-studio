# Running a Qt program from the build tree.
#
# Where Qt is a set of shared libraries (vcpkg's x64-windows triplet), a
# program finds its platform plugin (qwindows) only through a qt.conf beside
# it, QT_PLUGIN_PATH, or a plugins folder copied next to it. vcpkg copies the
# DLLs next to each executable, but not the plugins, so without help the
# program aborts at start-up: "no Qt platform plugin could be initialized".
#
# lilivy_qt_runtime(<target>) writes a qt.conf beside the executable that
# points at the plugins of the configuration being built: debug/Qt6/plugins
# for Debug, Qt6/plugins otherwise. The path comes from Qt's own imported
# plugin target, so it follows whatever install vcpkg made. The program then
# starts the same way from Visual Studio (F5), a console or Explorer, and so
# do the tests, which use it too: CI's msvc job is what checks it.
#
# The path is absolute, so this is for running in place, from the build
# tree: a copy of the executable elsewhere, or an install, needs its plugins
# deployed with it (windeployqt), which nothing does yet. Only Plugins is
# set; Qt's other paths (translations, data) resolve against the
# executable's folder, and whoever first needs one adds it here.
#
# Where Qt is static (vcpkg's x64-linux triplet) the plugins are linked into
# the executable, and this does nothing.

function(lilivy_qt_runtime target)
    get_target_property(qt_core_type Qt6::Core TYPE)
    if(NOT qt_core_type STREQUAL "SHARED_LIBRARY")
        return()
    endif()
    if(NOT WIN32)
        # A shared Qt on Linux is a system Qt, which knows its plugin path.
        return()
    endif()
    if(NOT TARGET Qt6::QWindowsIntegrationPlugin)
        # Without the target there is no path to write, and the program
        # would abort at start-up with nothing pointing back here.
        message(FATAL_ERROR
            "Qt is shared but its Qt6::QWindowsIntegrationPlugin target is "
            "missing, so ${target} could not find its platform plugin.")
    endif()

    # The platform plugin sits in <plugins>/platforms/: qt.conf names <plugins>.
    # Quoted, because qt.conf is read as INI by QSettings, which splits an
    # unquoted value at a comma and ends it at a semicolon.
    file(GENERATE
        OUTPUT "$<TARGET_FILE_DIR:${target}>/qt.conf"
        CONTENT "[Paths]\nPlugins = \"$<TARGET_FILE_DIR:Qt6::QWindowsIntegrationPlugin>/..\"\n")
endfunction()
