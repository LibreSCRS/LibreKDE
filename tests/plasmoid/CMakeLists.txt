# SPDX-License-Identifier: LGPL-2.1-or-later
# SPDX-FileCopyrightText: 2026 hirashix0

set(CMAKE_AUTOMOC ON)

# Pure (no D-Bus) capability → UI-state classification. Links only the agent
# client library's pure `AgentCapabilities` header + the classifier source.
add_executable(CardStateModelTest
    CardStateModelTest.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/CardStateModel.cpp
)
target_include_directories(CardStateModelTest PRIVATE
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src
)
target_link_libraries(CardStateModelTest
    PRIVATE GTest::gtest_main Qt6::Core LibreAgent::ClientQt
)
target_compile_features(CardStateModelTest PRIVATE cxx_std_23)
libreagent_gtest_discover_tests(CardStateModelTest
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en")

# SmartCardHandler driven by the FakeAgent over a private session bus (the
# shared D-Bus test harness). Runs under dbus-run-session.
#
# This target compiles the component's sources DIRECTLY rather than linking
# librekde-plasmoid, so a source added to the component must be added below too
# — otherwise it shows up as a link error that names none of the changed files.
#
# It links the fake-peer harness target ONLY (librekde-test-support), never the
# entry-point target: PlasmoidTestMain.cpp below is this suite's own main(), and
# linking both would be two main() definitions.
ecm_qt_declare_logging_category(PlasmoidTestLogging_SRCS
    HEADER plasmoid_log_categories.h
    IDENTIFIER LibreKDE::Plasmoid::Logging
    CATEGORY_NAME rs.librescrs.librekde.plasmoid
    DESCRIPTION "LibreKDE Plasma 6 plasmoid"
)

add_executable(SmartCardHandlerTest
    SmartCardHandlerTest.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/CardStateModel.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/SmartCardHandler.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/CardPhotoStore.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/CardPhotoProvider.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PlasmoidTestMain.cpp
    ${PlasmoidTestLogging_SRCS}
)
target_include_directories(SmartCardHandlerTest PRIVATE
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src
    ${CMAKE_CURRENT_BINARY_DIR}
    # CardPhotoProvider.cpp includes the export header GenerateExportHeader
    # emits into the plasmoid's binary dir (librekde_plasmoid_export.h).
    ${CMAKE_BINARY_DIR}/components/plasmoid
)
target_link_libraries(SmartCardHandlerTest
    PRIVATE GTest::gtest LibreAgent::ClientQt librekde-agentclient librekde-test-support librekde-signing
            Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::DBus Qt6::Test
            KF6::I18n KF6::CoreAddons KF6::KIOGui KF6::Service
)
target_compile_features(SmartCardHandlerTest PRIVATE cxx_std_23)
libreagent_private_session_bus(SmartCardHandlerTest)
# A wedged test under dbus-run-session must fail in minutes, not consume the
# runner's whole wall.
libreagent_gtest_discover_tests(SmartCardHandlerTest
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en;${LIBREAGENT_PRIVATE_BUS_ENV}"
    PROPERTIES TIMEOUT 120)

# "Start service" against a session bus on which the agent is installed but not
# running (librekde_activatable_agent_bus, tests/CMakeLists.txt).
add_executable(AgentStartTest
    start/AgentStartTest.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/CardStateModel.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/SmartCardHandler.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/CardPhotoStore.cpp
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src/CardPhotoProvider.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PlasmoidTestMain.cpp
    ${PlasmoidTestLogging_SRCS}
)
target_include_directories(AgentStartTest PRIVATE
    ${CMAKE_SOURCE_DIR}/components/plasmoid/src
    ${CMAKE_CURRENT_BINARY_DIR}
    ${CMAKE_BINARY_DIR}/components/plasmoid
)
target_link_libraries(AgentStartTest
    PRIVATE GTest::gtest LibreAgent::ClientQt librekde-agentclient librekde-test-support librekde-signing
            Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::DBus Qt6::Test
            KF6::I18n KF6::CoreAddons KF6::KIOGui KF6::Service
)
target_compile_features(AgentStartTest PRIVATE cxx_std_23)
librekde_activatable_agent_bus(AgentStartTest)
libreagent_gtest_discover_tests(AgentStartTest
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en;${LIBREAGENT_PRIVATE_BUS_ENV}"
    PROPERTIES TIMEOUT 120)

# "Start service" and "Refresh" clicked in the widget's own QML (CardDetail.qml
# and the state components it loads), through this build's org.librescrs.smartcard
# plugin, on the same activatable-agent bus. It compiles none of the component's
# sources: the plugin is the component, as plasmashell loads it.
add_executable(AgentControlClickTest
    start/AgentControlClickTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PlasmoidTestMain.cpp
)
target_compile_definitions(AgentControlClickTest PRIVATE
    LIBREKDE_QML_IMPORT_DIR="${CMAKE_BINARY_DIR}/qml"
    LIBREKDE_PLASMOID_UI_DIR="${CMAKE_SOURCE_DIR}/components/plasmoid/package/contents/ui"
)
target_link_libraries(AgentControlClickTest
    PRIVATE GTest::gtest librekde-test-support Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::DBus Qt6::Test
)
target_compile_features(AgentControlClickTest PRIVATE cxx_std_23)
add_dependencies(AgentControlClickTest librekde-plasmoidplugin)
librekde_activatable_agent_bus(AgentControlClickTest)
# QT_FORCE_STDERR_LOGGING: the QML engine aborts the process when a button is
# destroyed under its own signal handler, and without a terminal Qt sends that
# one line to the journal, leaving the test log with an abort and no reason.
libreagent_gtest_discover_tests(AgentControlClickTest
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en;QT_FORCE_STDERR_LOGGING=1;${LIBREAGENT_PRIVATE_BUS_ENV}"
    PROPERTIES TIMEOUT 120)

# The certificate question in the widget's own QML, answered with the mouse. As
# above, the plugin of this build is the component; the agent is the shared
# double on a private bus.
add_executable(SignQuestionViewTest
    SignQuestionViewTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PlasmoidTestMain.cpp
)
target_compile_definitions(SignQuestionViewTest PRIVATE
    LIBREKDE_QML_IMPORT_DIR="${CMAKE_BINARY_DIR}/qml"
    LIBREKDE_PLASMOID_UI_DIR="${CMAKE_SOURCE_DIR}/components/plasmoid/package/contents/ui"
)
target_link_libraries(SignQuestionViewTest
    PRIVATE GTest::gtest LibreAgent::ClientQt librekde-test-support
            Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::DBus Qt6::Test
)
target_compile_features(SignQuestionViewTest PRIVATE cxx_std_23)
add_dependencies(SignQuestionViewTest librekde-plasmoidplugin)
libreagent_private_session_bus(SignQuestionViewTest)
libreagent_gtest_discover_tests(SignQuestionViewTest
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en;QT_FORCE_STDERR_LOGGING=1;${LIBREAGENT_PRIVATE_BUS_ENV}"
    PROPERTIES TIMEOUT 120)
