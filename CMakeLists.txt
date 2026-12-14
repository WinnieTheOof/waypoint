cmake_minimum_required(VERSION 3.21)
project(waypoint LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 6.9 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test WebEngineQuick)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB waypoint_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM waypoint_sources ${CMAKE_SOURCE_DIR}/src/main.cpp ${CMAKE_SOURCE_DIR}/src/native_host.cpp)
add_library(waypoint_core STATIC ${waypoint_sources})
target_include_directories(waypoint_core PUBLIC src)
target_link_libraries(waypoint_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::WebEngineQuick)
target_compile_options(waypoint_core PUBLIC -Wall -Wextra)

add_executable(waypoint src/main.cpp src/resources.qrc)
target_link_libraries(waypoint PRIVATE waypoint_core)
add_executable(waypoint-native src/native_host.cpp)
target_link_libraries(waypoint-native PRIVATE waypoint_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(waypoint_tests tests/waypoint_tests.cpp src/resources.qrc)
target_link_libraries(waypoint_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME waypoint_tests COMMAND waypoint_tests)
set_tests_properties(waypoint_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
  add_executable(waypoint_portal_tests tests/portal_tests.cpp)
  target_link_libraries(waypoint_portal_tests PRIVATE waypoint_core Qt6::Test)
  add_test(NAME waypoint_portal_test
    COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:waypoint_portal_tests>)
  set_tests_properties(waypoint_portal_test PROPERTIES TIMEOUT 25)
endif()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS waypoint RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/waypoint.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/waypoint.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/waypoint)
