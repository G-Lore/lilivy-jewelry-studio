# lilivy: the application — the entry point, and nothing else. Everything it
# shows lives in lilivy_ui, where the tests can reach it.

add_executable(lilivy main.cpp)

# A GUI program on Windows: no console window. Qt6::EntryPoint, which
# Qt6::Core links for such a target, supplies the WinMain that calls main.
set_target_properties(lilivy PROPERTIES WIN32_EXECUTABLE ON)

target_link_libraries(lilivy PRIVATE lilivy::ui)
lilivy_set_warnings(lilivy)
# Where Qt is shared (Windows), a qt.conf beside the program finds its plugins.
lilivy_qt_runtime(lilivy)
