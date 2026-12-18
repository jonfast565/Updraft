function(updraft_add_test name)
  cmake_parse_arguments(T "" "" "SOURCES;LIBS" ${ARGN})
  add_executable(${name} ${T_SOURCES})
  target_link_libraries(${name} PRIVATE Qt6::Test ${T_LIBS})
  add_test(NAME ${name} COMMAND ${name})
endfunction()

add_library(updraft_testsupport STATIC support/FakeGitHub.cpp support/FakeGitHub.h support/StaticHost.cpp support/StaticHost.h support/TestUtil.h)
target_link_libraries(updraft_testsupport PUBLIC Qt6::Core Qt6::Network Qt6::Test)

updraft_add_test(tst_base_text SOURCES base/tst_base_text.cpp LIBS Updraft::base)
updraft_add_test(tst_base_version SOURCES base/tst_base_version.cpp LIBS Updraft::base)
updraft_add_test(tst_base_json SOURCES base/tst_base_json.cpp LIBS Updraft::base)
updraft_add_test(tst_qtjson SOURCES core/tst_qtjson.cpp LIBS Updraft::core)
updraft_add_test(tst_base_fstime SOURCES base/tst_base_fstime.cpp LIBS Updraft::base)
updraft_add_test(tst_db SOURCES db/tst_db.cpp LIBS Updraft::db)
updraft_add_test(tst_version  SOURCES core/tst_version.cpp  LIBS Updraft::core)
updraft_add_test(tst_redirect SOURCES core/tst_redirect.cpp  LIBS Updraft::core)
updraft_add_test(tst_progress SOURCES core/tst_progress.cpp LIBS Updraft::core)
updraft_add_test(tst_crypto   SOURCES core/tst_crypto.cpp   LIBS Updraft::model)
updraft_add_test(tst_manifest SOURCES model/tst_manifest.cpp LIBS Updraft::model)
updraft_add_test(tst_policy   SOURCES model/tst_policy.cpp  LIBS Updraft::model)
updraft_add_test(tst_install_schedule_dst SOURCES model/tst_install_schedule_dst.cpp LIBS Updraft::model)
updraft_add_test(tst_fleetlib SOURCES fleet/tst_fleetlib.cpp LIBS Updraft::fleet)
updraft_add_test(tst_rulelang SOURCES fleet/tst_rulelang.cpp LIBS Updraft::fleet)
target_compile_definitions(tst_rulelang PRIVATE RULE_DOC_PATH="${PROJECT_SOURCE_DIR}/docs/rule-language.md")
updraft_add_test(tst_state    SOURCES state/tst_state.cpp   LIBS Updraft::state)
updraft_add_test(tst_github   SOURCES github/tst_github.cpp     LIBS Updraft::github updraft_testsupport)
updraft_add_test(tst_download SOURCES transfer/tst_download.cpp LIBS Updraft::transfer Updraft::github updraft_testsupport)
updraft_add_test(tst_m1_flow  SOURCES integration/tst_m1_flow.cpp
  LIBS Updraft::transfer Updraft::github Updraft::model updraft_testsupport)

updraft_add_test(tst_uds_compile SOURCES uds/tst_uds_compile.cpp LIBS Updraft::uds_lang)
updraft_add_test(tst_uds_golden SOURCES uds/tst_uds_golden.cpp LIBS Updraft::uds_lang)
target_compile_definitions(tst_uds_golden PRIVATE UDS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/uds")
updraft_add_test(tst_uds_run SOURCES uds/tst_uds_run.cpp LIBS Updraft::uds_runtime Updraft::uds_persist)
target_compile_definitions(tst_uds_run PRIVATE CMAKE_COMMAND_PATH="${CMAKE_COMMAND}")
updraft_add_test(tst_uds_platform SOURCES uds/tst_uds_platform.cpp LIBS Updraft::uds_runtime Updraft::uds_lang)
updraft_add_test(tst_uds_extend SOURCES uds/tst_uds_extend.cpp LIBS Updraft::uds_runtime Qt6::Core)
updraft_add_test(tst_package SOURCES tst_package.cpp LIBS Updraft::package)

# The setup library once more, built with a throwaway test publisher key, as UPDRAFT_SETUP_PUBLIC_KEY would build it.
get_target_property(_setup_sources updraft_setup_static SOURCES)
list(TRANSFORM _setup_sources PREPEND "${PROJECT_SOURCE_DIR}/libs/setup/")
add_library(updraft_setup_keytest STATIC ${_setup_sources})
target_include_directories(updraft_setup_keytest PUBLIC $<TARGET_PROPERTY:updraft_setup_static,INCLUDE_DIRECTORIES>)
target_compile_definitions(updraft_setup_keytest PUBLIC UPDRAFT_SETUP_STATIC_DEFINE
  PRIVATE UPDRAFT_SETUP_PUBLIC_KEY="Ji+QHnw81A8CDX2XBhlxfBSW1vgU4Tyx8GjaGG+9QMs=")
target_link_libraries(updraft_setup_keytest PUBLIC $<TARGET_PROPERTY:updraft_setup_static,LINK_LIBRARIES>)
updraft_add_test(tst_setup_key SOURCES setup/tst_setup_key.cpp
  LIBS updraft_setup_keytest)
target_compile_definitions(tst_setup_key PRIVATE EXAMPLE_DIR="${PROJECT_SOURCE_DIR}/examples/hello-app")

updraft_add_test(tst_setup SOURCES setup/tst_setup.cpp LIBS Updraft::setup Updraft::package Updraft::uds_lang)
target_compile_definitions(tst_setup PRIVATE EXAMPLE_DIR="${PROJECT_SOURCE_DIR}/examples/hello-app"
  UPDRAFTCTL_EXE="$<TARGET_FILE:updraftctl>" CMAKE_COMMAND_PATH="${CMAKE_COMMAND}")
add_dependencies(tst_setup updraftctl)
if(TARGET updraft-setup-static)
  target_compile_definitions(tst_setup PRIVATE UPDRAFT_SETUP_STATIC_EXE="$<TARGET_FILE:updraft-setup-static>")
  add_dependencies(tst_setup updraft-setup-static)
endif()
if(TARGET updraft-setup)
  target_compile_definitions(tst_setup PRIVATE UPDRAFT_SETUP_EXE="$<TARGET_FILE:updraft-setup>")
  add_dependencies(tst_setup updraft-setup)
endif()
if(TARGET Qt6::Widgets)
  updraft_add_test(tst_ui SOURCES ui/tst_ui.cpp LIBS Updraft::ui Updraft::agent Updraft::package Updraft::uds_lang updraft_testsupport Qt6::Widgets)
  target_compile_definitions(tst_ui PRIVATE UPDRAFTCTL_EXE="$<TARGET_FILE:updraftctl>")
  add_dependencies(tst_ui updraftctl)
  updraft_add_test(tst_fleet_ui SOURCES fleet_ui/tst_fleet_ui.cpp LIBS Updraft::fleet_ui Updraft::ui updraft_fleetserver Qt6::Widgets)
  target_compile_definitions(tst_fleet_ui PRIVATE UPDRAFTCTL_EXE="$<TARGET_FILE:updraftctl>")
  add_dependencies(tst_fleet_ui updraftctl)
  updraft_add_test(tst_setup_wizard SOURCES setup/tst_setup_wizard.cpp LIBS Updraft::setup_ui Updraft::package Updraft::uds_lang Qt6::Widgets)
  target_compile_definitions(tst_setup_wizard PRIVATE EXAMPLE_DIR="${PROJECT_SOURCE_DIR}/examples/hello-app"
    INTEGRATED_DIR="${PROJECT_SOURCE_DIR}/examples/integrated-app" UPDRAFT_SETUP_EXE="$<TARGET_FILE:updraft-setup>")
  add_dependencies(tst_setup_wizard updraft-setup)
  updraft_add_test(tst_activation SOURCES setup/tst_activation.cpp
    LIBS Updraft::setup_ui Updraft::setup Updraft::package Updraft::uds_lang Updraft::core Qt6::Widgets Qt6::Network)
  target_compile_definitions(tst_activation PRIVATE ACTIVATION_SERVER_EXE="$<TARGET_FILE:updraft-activation-server>"
    UPDRAFT_SETUP_EXE="$<TARGET_FILE:updraft-setup>")
  add_dependencies(tst_activation updraft-activation-server updraft-setup)
endif()

updraft_add_test(tst_external SOURCES agent/tst_external.cpp LIBS Updraft::agent Updraft::package Updraft::uds_lang updraft_testsupport)
updraft_add_test(tst_agent SOURCES agent/tst_agent.cpp LIBS Updraft::agent Updraft::package Updraft::uds_lang updraft_testsupport)
target_compile_definitions(tst_agent PRIVATE CMAKE_COMMAND_PATH="${CMAKE_COMMAND}" UPDRAFT_SWAP_EXE="$<TARGET_FILE:updraft-swap>")
add_dependencies(tst_agent updraft-swap)
updraft_add_test(tst_source SOURCES agent/tst_source.cpp LIBS Updraft::agent Updraft::package Updraft::uds_lang updraft_testsupport)
target_compile_definitions(tst_source PRIVATE UPDRAFTCTL_EXE="$<TARGET_FILE:updraftctl>")
add_dependencies(tst_source updraftctl)
updraft_add_test(tst_notify SOURCES notify/tst_notify.cpp LIBS Updraft::notify)
updraft_add_test(tst_fleet SOURCES agent/tst_fleet.cpp LIBS Updraft::agent Updraft::package Updraft::uds_lang updraft_fleetserver updraft_testsupport)
target_compile_definitions(tst_fleet PRIVATE UPDRAFTCTL_EXE="$<TARGET_FILE:updraftctl>" CMAKE_COMMAND_PATH="${CMAKE_COMMAND}")
add_dependencies(tst_fleet updraftctl)
updraft_add_test(tst_linux_packaging SOURCES setup/tst_linux_packaging.cpp ${CMAKE_SOURCE_DIR}/apps/updraftctl/NativePackaging.cpp
                 LIBS Updraft::package Updraft::uds_lang Updraft::uds_runtime Updraft::core)
target_include_directories(tst_linux_packaging PRIVATE ${CMAKE_SOURCE_DIR}/apps/updraftctl)
target_compile_definitions(tst_linux_packaging PRIVATE UPDRAFTCTL_EXE="$<TARGET_FILE:updraftctl>")
add_dependencies(tst_linux_packaging updraftctl)

updraft_add_test(tst_publish SOURCES publish/tst_publish.cpp LIBS Updraft::publish Updraft::agent Updraft::package Updraft::uds_lang updraft_testsupport)
target_compile_definitions(tst_publish PRIVATE UPDRAFTCTL_EXE="$<TARGET_FILE:updraftctl>")
add_dependencies(tst_publish updraftctl)
updraft_add_test(tst_fuzz SOURCES fuzz/tst_fuzz.cpp LIBS Updraft::agent Updraft::fleet Updraft::model Updraft::package Updraft::uds_lang Updraft::setup)
target_compile_definitions(tst_fuzz PRIVATE UDS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/uds")
updraft_add_test(tst_installer SOURCES installer/tst_installer.cpp LIBS Updraft::uds_lang Updraft::uds_runtime)
target_compile_definitions(tst_installer PRIVATE INSTALLER_TEMPLATE="${PROJECT_SOURCE_DIR}/installer/updraft.uds.in"
  SOURCE_ROOT="${PROJECT_SOURCE_DIR}" CMAKE_COMMAND_PATH="${CMAKE_COMMAND}" UPDRAFTD_EXE="$<TARGET_FILE:updraftd>")
add_dependencies(tst_installer updraftd)
updraft_add_test(tst_client SOURCES client/tst_client.cpp LIBS Updraft::client)

add_test(NAME smoke_updraftctl
  COMMAND ${CMAKE_COMMAND} -DUPDRAFTCTL=$<TARGET_FILE:updraftctl> -DEXAMPLE=${PROJECT_SOURCE_DIR}/examples/hello-app
          -DGRAMMAR=${PROJECT_SOURCE_DIR}/tools/vscode-uds/syntaxes/uds.tmLanguage.json
          -DWORK=${CMAKE_CURRENT_BINARY_DIR}/smoke_updraftctl -P ${CMAKE_CURRENT_SOURCE_DIR}/smoke_updraftctl.cmake)

updraft_add_test(tst_swap SOURCES swap/tst_swap.cpp LIBS Updraft::swap Updraft::setup Updraft::package Updraft::uds_lang)
target_compile_definitions(tst_swap PRIVATE CMAKE_COMMAND_PATH="${CMAKE_COMMAND}" UPDRAFT_SWAP_EXE="$<TARGET_FILE:updraft-swap>")
add_dependencies(tst_swap updraft-swap)

# Native integration tests: the real OS instead of the sandbox (shortcuts, file associations, default apps).
if(WIN32 AND UPDRAFT_WINDOWS_SUPPORT)
  # Writes only below HKCU and a temporary Start Menu folder, and removes them again.
  updraft_add_test(tst_native_win SOURCES native/tst_native_win.cpp LIBS Updraft::uds_runtime Updraft::uds_lang ole32 shell32 shlwapi advapi32)
elseif(APPLE)
  # Changes this Mac's LaunchServices settings for a made-up file type: skipped unless UPDRAFT_NATIVE_TESTS=1.
  # updraftctl macapp/dmg/pkg (needs macdeployqt from the Qt used for the build)
  find_program(UPDRAFT_MACDEPLOYQT macdeployqt HINTS "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}" "${Qt6_DIR}/../../../bin" NO_DEFAULT_PATH)
  if(UPDRAFT_MACDEPLOYQT AND TARGET updraft-setup)
    updraft_add_test(tst_mac_packaging SOURCES setup/tst_mac_packaging.cpp LIBS Updraft::package Updraft::uds_lang Qt6::Gui)
    target_compile_definitions(tst_mac_packaging PRIVATE UPDRAFTCTL_EXE="$<TARGET_FILE:updraftctl>" UPDRAFT_SETUP_EXE="$<TARGET_FILE:updraft-setup>"
      MACDEPLOYQT_EXE="${UPDRAFT_MACDEPLOYQT}" BUILD_DIR="${PROJECT_BINARY_DIR}")
    add_dependencies(tst_mac_packaging updraftctl updraft-setup)
    set_tests_properties(tst_mac_packaging PROPERTIES TIMEOUT 600)
  endif()
  updraft_add_test(tst_native_mac SOURCES native/tst_native_mac.mm LIBS Updraft::uds_runtime Updraft::uds_lang "-framework AppKit" "-framework UniformTypeIdentifiers")
  set_source_files_properties(native/tst_native_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
elseif(UNIX)
  # Uses a temporary XDG home; needs xdg-mime (xdg-utils), skipped without it.
  updraft_add_test(tst_native_linux SOURCES native/tst_native_linux.cpp LIBS Updraft::uds_runtime Updraft::uds_lang)
endif()
