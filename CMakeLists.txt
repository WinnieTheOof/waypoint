cmake_minimum_required(VERSION 3.21)
project(waypoint LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 6.9 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 Sql Test WebEngineQuick)
if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 17)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
else()
  find_package(Qt6 6.9 REQUIRED COMPONENTS DBus)
endif()

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB waypoint_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM waypoint_sources ${CMAKE_SOURCE_DIR}/src/main.cpp ${CMAKE_SOURCE_DIR}/src/native_host.cpp)
if(APPLE)
  list(REMOVE_ITEM waypoint_sources ${CMAKE_SOURCE_DIR}/src/portalfilepicker.cpp ${CMAKE_SOURCE_DIR}/src/portalfilepicker.h)
  list(APPEND waypoint_sources src/mac/filepicker.mm src/mac/menubar.h src/mac/menubar.mm src/mac/microphone.mm)
endif()
add_library(waypoint_core STATIC ${waypoint_sources})
target_include_directories(waypoint_core PUBLIC src)
target_link_libraries(waypoint_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Sql Qt6::WebEngineQuick)
target_compile_options(waypoint_core PUBLIC -Wall -Wextra)

add_executable(waypoint src/main.cpp src/resources.qrc)
target_link_libraries(waypoint PRIVATE waypoint_core)
if(APPLE)
  target_compile_options(waypoint_core PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_link_libraries(waypoint_core PRIVATE "-framework AppKit" "-framework AVFoundation" "-framework Foundation" "-framework UniformTypeIdentifiers")
  target_sources(waypoint PRIVATE share/macos/Waypoint.icns)
  set_source_files_properties(share/macos/Waypoint.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(waypoint PROPERTIES MACOSX_BUNDLE TRUE OUTPUT_NAME Waypoint INSTALL_RPATH "@executable_path/../Frameworks"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/share/macos/Info.plist.in")
else()
  target_link_libraries(waypoint_core PUBLIC Qt6::DBus)
  add_executable(waypoint-native src/native_host.cpp)
  target_link_libraries(waypoint-native PRIVATE waypoint_core)
endif()

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(waypoint_tests tests/waypoint_tests.cpp src/resources.qrc)
target_link_libraries(waypoint_tests PRIVATE waypoint_core Qt6::Test)
# GCC runs out of memory optimizing the large window fixture on 2 GB builders.
# Keep the browser and the shared core at their normal release settings.
set_property(SOURCE tests/waypoint_tests.cpp APPEND PROPERTY COMPILE_OPTIONS
  "$<$<AND:$<CXX_COMPILER_ID:GNU>,$<CONFIG:Release>>:-O0>")
add_test(NAME waypoint_tests COMMAND waypoint_tests)
set_tests_properties(waypoint_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(model_options_tests tests/model_options_tests.cpp)
target_link_libraries(model_options_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME model_options_tests COMMAND model_options_tests)
set_tests_properties(model_options_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(settings_import_tests tests/settings_import_tests.cpp)
target_link_libraries(settings_import_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME settings_import_tests COMMAND settings_import_tests)
set_tests_properties(settings_import_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(privacy_blocker_tests tests/privacy_blocker_tests.cpp)
target_link_libraries(privacy_blocker_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME privacy_blocker_tests COMMAND privacy_blocker_tests)
set_tests_properties(privacy_blocker_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(chat_knowledge_tests tests/chat_knowledge_tests.cpp)
target_link_libraries(chat_knowledge_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME chat_knowledge_tests COMMAND chat_knowledge_tests)
set_tests_properties(chat_knowledge_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(multi_provider_tests tests/multi_provider_tests.cpp)
target_link_libraries(multi_provider_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME multi_provider_tests COMMAND multi_provider_tests)
set_tests_properties(multi_provider_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(agentic_workflows_tests tests/agentic_workflows_tests.cpp)
target_link_libraries(agentic_workflows_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME agentic_workflows_tests COMMAND agentic_workflows_tests)
set_tests_properties(agentic_workflows_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(browser_polish_tests tests/browser_polish_tests.cpp)
target_link_libraries(browser_polish_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME browser_polish_tests COMMAND browser_polish_tests)
set_tests_properties(browser_polish_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(mcp_projects_tests tests/mcp_projects_tests.cpp)
target_link_libraries(mcp_projects_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME mcp_projects_tests COMMAND mcp_projects_tests)
set_tests_properties(mcp_projects_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(extensions_tests tests/extensions_tests.cpp)
target_link_libraries(extensions_tests PRIVATE waypoint_core Qt6::Test)
add_test(NAME extensions_tests COMMAND extensions_tests)
set_tests_properties(extensions_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(NOT APPLE AND DBUS_RUN_SESSION)
  add_executable(waypoint_portal_tests tests/portal_tests.cpp)
  target_link_libraries(waypoint_portal_tests PRIVATE waypoint_core Qt6::Test)
  add_test(NAME waypoint_portal_test
    COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:waypoint_portal_tests>)
  set_tests_properties(waypoint_portal_test PROPERTIES TIMEOUT 25)
endif()

if(APPLE)
  install(TARGETS waypoint BUNDLE DESTINATION .)
else()
  # `cmake --install build --prefix ~/.local` puts the app in the launcher
  # before it is packaged; a package installs the same files under /usr.
  include(GNUInstallDirs)
  install(TARGETS waypoint RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES share/waypoint.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES share/waypoint.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
  install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/waypoint)
endif()

add_executable(team_memory_tests tests/team_memory_tests.cpp src/teammemory.cpp)
target_include_directories(team_memory_tests PRIVATE src)
target_link_libraries(team_memory_tests PRIVATE Qt6::Core Qt6::Network Qt6::Test)
add_test(NAME team_memory_tests COMMAND team_memory_tests)

find_program(PYTHON3_EXECUTABLE python3)
if(PYTHON3_EXECUTABLE)
  add_test(NAME team_memory_contract_tests
    COMMAND ${PYTHON3_EXECUTABLE} -B -m unittest discover -s ${CMAKE_SOURCE_DIR}/tests -p team_memory_contract_tests.py -v)
endif()

add_executable(oauth_connector_tests tests/oauth_connector_tests.cpp src/oauthconnector.cpp)
target_include_directories(oauth_connector_tests PRIVATE src)
target_link_libraries(oauth_connector_tests PRIVATE Qt6::Core Qt6::Network Qt6::Test)
add_test(NAME oauth_connector_tests COMMAND oauth_connector_tests)
