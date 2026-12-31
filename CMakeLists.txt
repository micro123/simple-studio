cmake_minimum_required(VERSION 3.24)
project(
  simple_studio
  VERSION 0.1.0
  LANGUAGES C CXX)
include(GNUInstallDirs)
include(CTest)
set(STUDIO_WINDOWS_UI_PYTHON
    ""
    CACHE FILEPATH
          "Python with pywin32 and Pillow for isolated Windows UI regression")

option(STUDIO_NATIVE_ASSISTANT "Use the in-process C++ assistant instead of the browser" ON)
set(studio_default_source "")
if(NOT libsimple_DIR
   AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../libsimple/CMakeLists.txt")
  set(studio_default_source "${CMAKE_CURRENT_SOURCE_DIR}/../libsimple")
endif()
set(STUDIO_LIBSIMPLE_SOURCE_DIR
    "${studio_default_source}"
    CACHE PATH "libsimple checkout, or empty to consume an installed SDK")
if(STUDIO_LIBSIMPLE_SOURCE_DIR)
  if(STUDIO_NATIVE_ASSISTANT)
    set(LIBSIMPLE_BUILD_ASSISTANT_NATIVE_GUI ON)
  elseif(WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING))
    set(LIBSIMPLE_BUILD_ASSISTANT ON)
  endif()
  if(WIN32)
    set(LIBSIMPLE_HOST_RUNTIME_DIRS ${STUDIO_RUNTIME_DIRS})
  endif()
  if(STUDIO_NATIVE_ASSISTANT)
    set(LIBSIMPLE_BUILD_NATIVE_GUI_CEF OFF)
    set(LIBSIMPLE_BUILD_NATIVE_GUI_WEBVIEW2 OFF)
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(LIBSIMPLE_BUILD_NATIVE_GUI_CEF ON)
  elseif(WIN32)
    set(LIBSIMPLE_BUILD_NATIVE_GUI_WEBVIEW2 ON)
  endif()
  set(LIBSIMPLE_BUILD_NATIVE_GUI ON)
  set(LIBSIMPLE_BUILD_GPU ON)
  set(LIBSIMPLE_BUILD_NATIVE_GUI_SCRIPT ON)
  set(LIBSIMPLE_BUILD_CRYPTO ON)
  set(LIBSIMPLE_BUILD_TESTS OFF)
  set(LIBSIMPLE_BUILD_EXAMPLES OFF)
  add_subdirectory("${STUDIO_LIBSIMPLE_SOURCE_DIR}" _deps/libsimple
                   EXCLUDE_FROM_ALL)
  include(
    "${STUDIO_LIBSIMPLE_SOURCE_DIR}/cmake/LibsimpleRuntimeDeployment.cmake")
else()
  set(studio_components native_gui native_gui_gpu native_gui_script image
                        Crypto)
  if(STUDIO_NATIVE_ASSISTANT)
    list(APPEND studio_components assistant_native_gui)
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND studio_components native_gui_cef)
  elseif(WIN32)
    list(APPEND studio_components native_gui_webview2)
  endif()
  find_package(libsimple CONFIG REQUIRED COMPONENTS ${studio_components})
  message(STATUS "Studio SDK: ${libsimple_DIR}")
endif()
set(STUDIO_RUNTIME_DIRS
    ""
    CACHE STRING "Additional runtime DLL directories for libsimple deployment")

if(TARGET libsimple::script_python_plugin)
  find_package(Python3 3.12 REQUIRED COMPONENTS Interpreter Development.Embed)
endif()

function(studio_executable name)
  add_executable(${name} ${ARGN})
  target_compile_features(${name} PRIVATE cxx_std_23)
  if(MSVC)
    target_compile_options(${name} PRIVATE /utf-8)
  endif()
  target_link_libraries(${name} PRIVATE libsimple::native_gui)
  if(name STREQUAL "simple-studio-preview")
    set(studio_backend_roots)
    foreach(backend lua python)
      if(TARGET libsimple::script_${backend}_plugin)
        list(APPEND studio_backend_roots libsimple::script_${backend}_plugin)
      endif()
    endforeach()
    set(studio_backend_dirs ${STUDIO_RUNTIME_DIRS})
    if(TARGET Python3::Python)
      list(APPEND studio_backend_dirs ${Python3_RUNTIME_LIBRARY_DIRS}
           "$<TARGET_FILE_DIR:Python3::Python>")
    endif()
    libsimple_deploy_runtime(
      TARGET ${name} ROOT_TARGETS ${studio_backend_roots} SEARCH_DIRECTORIES
      ${studio_backend_dirs})
  elseif(
    WIN32
    AND name STREQUAL "studio-author"
    AND TARGET libsimple::assistant)
    libsimple_deploy_runtime(
      TARGET
      ${name}
      ROOT_TARGETS
      libsimple::agent_provider
      libsimple::agent_bridge
      libsimple::agent
      libsimple::network
      SEARCH_DIRECTORIES
      ${STUDIO_RUNTIME_DIRS})
  else()
    libsimple_deploy_runtime(TARGET ${name} SEARCH_DIRECTORIES
                             ${STUDIO_RUNTIME_DIRS})
  endif()
endfunction()

if(BUILD_TESTING
   AND WIN32
   AND STUDIO_WINDOWS_UI_PYTHON
   AND STUDIO_LIBSIMPLE_SOURCE_DIR)
  add_test(
    NAME studio_workbench_documents_windows
    COMMAND
      "${STUDIO_WINDOWS_UI_PYTHON}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/isolated_win32.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/workbench_documents_windows.py"
      "$<TARGET_FILE_DIR:simple-studio>"
      "$<TARGET_FILE:libsimple_native_devtools>"
      "${CMAKE_CURRENT_BINARY_DIR}/workbench-ui")
  set_tests_properties(
    studio_workbench_documents_windows
    PROPERTIES
      ENVIRONMENT
      "PYTHONPATH=${STUDIO_LIBSIMPLE_SOURCE_DIR}/tools/automation;PYTHONUTF8=1"
      ENVIRONMENT_MODIFICATION
      "PATH=path_list_prepend:$<TARGET_FILE_DIR:simple-studio>"
      RUN_SERIAL
      TRUE
      TIMEOUT
      240)
endif()

find_package(nlohmann_json 3.12 CONFIG REQUIRED)
studio_executable(
  simple-studio
  src/assistant.cpp
  src/assistant_settings.cpp
  src/design_library.cpp
  src/design_library_ui.cpp
  src/main.cpp
  src/frame_panel.cpp
  src/trace_panel.cpp
  src/preview.cpp
  src/record.cpp
  src/project.cpp
  src/project_index.cpp
  src/workspace.cpp
  src/documents.cpp
  src/source_edit.cpp
  src/design.cpp
  src/design_input.cpp
  src/design_experience.cpp
  src/toolbox.cpp
  src/design_component.cpp
  src/design_model.cpp
  src/selection_properties.cpp
  src/selection_panel.cpp
  src/design_options.cpp
  src/resources.cpp
  src/canvas_bridge.cpp
  src/project_preview.cpp
  src/preview_transport.cpp
  src/candidate_review.cpp
  src/candidate_render.cpp
  src/preview_snapshot.cpp
  src/artboard_render.cpp
  src/artboards.cpp
  src/artboard_settings.cpp
  src/layout_inspector.cpp
  src/project_properties.cpp
  src/property_panel.cpp
  src/project_run.cpp)
if(STUDIO_NATIVE_ASSISTANT)
  target_compile_definitions(simple-studio PRIVATE STUDIO_NATIVE_ASSISTANT=1)
  target_sources(simple-studio PRIVATE src/native_assistant.cpp)
  target_link_libraries(simple-studio PRIVATE libsimple::assistant_native_gui)
  libsimple_install_assistant_profile(TARGET simple-studio DIRECTORY assistant
    EXTRA_DOCS README.md templates examples)
  if(STUDIO_LIBSIMPLE_SOURCE_DIR)
    if(BUILD_TESTING)
      add_subdirectory("${STUDIO_LIBSIMPLE_SOURCE_DIR}/tests/assistant_runtime" assistant-check)
    endif()
    file(GLOB sdk_guides CONFIGURE_DEPENDS "${STUDIO_LIBSIMPLE_SOURCE_DIR}/docs/guides/native-gui*.md")
    libsimple_install_knowledge(TARGET simple-studio APP_ID simple-studio MODULE_ID native-gui
      DIRECTORY "${STUDIO_LIBSIMPLE_SOURCE_DIR}/examples/native_gui"
      EXTRA_DOCS ${sdk_guides})
  elseif(libsimple_NATIVE_GUI_HANDBOOK)
    libsimple_install_knowledge(TARGET simple-studio APP_ID simple-studio MODULE_ID native-gui
      DIRECTORY "${libsimple_NATIVE_GUI_HANDBOOK}")
  endif()
else()
  include(cmake/StudioAssistantCef.cmake)
endif()
# profile.hpp returns JSON by value. Every caller in a binary must agree on its
# layout.
target_compile_definitions(simple-studio PRIVATE JSON_DIAGNOSTIC_POSITIONS=1)
include(cmake/StudioShell.cmake)
add_dependencies(simple-studio studio-ui)
install(FILES ${studio_shell} DESTINATION "${CMAKE_INSTALL_BINDIR}/ui")
add_subdirectory(preview_host)
studio_executable(simple-studio-preview preview_host/main.cpp)
add_dependencies(simple-studio-preview studio-ui)
target_link_libraries(simple-studio-preview PRIVATE studio-preview-host)
add_dependencies(simple-studio simple-studio-preview)

# Script backends are optional SDK plugins; stage the available public targets
# beside this worker.
set(studio_script_plugins)
foreach(backend lua python)
  if(TARGET libsimple::script_${backend}_plugin)
    list(APPEND studio_script_plugins libsimple::script_${backend}_plugin)
  endif()
endforeach()
if(studio_script_plugins)
  add_custom_target(studio-script-backends)
  foreach(plugin IN LISTS studio_script_plugins)
    add_custom_command(
      TARGET studio-script-backends
      POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory
              "$<TARGET_FILE_DIR:simple-studio-preview>/libsimple/plugins"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${plugin}>"
              "$<TARGET_FILE_DIR:simple-studio-preview>/libsimple/plugins"
      VERBATIM)
    add_dependencies(studio-script-backends ${plugin})
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND STUDIO_LIBSIMPLE_SOURCE_DIR)
      get_target_property(studio_plugin_target ${plugin} ALIASED_TARGET)
      set_property(
        TARGET ${studio_plugin_target}
        PROPERTY INSTALL_RPATH "$ORIGIN/../../../${CMAKE_INSTALL_LIBDIR}")
      install(TARGETS ${studio_plugin_target}
              LIBRARY DESTINATION "${CMAKE_INSTALL_BINDIR}/libsimple/plugins")
    else()
      install(FILES "$<TARGET_FILE:${plugin}>"
              DESTINATION "${CMAKE_INSTALL_BINDIR}/libsimple/plugins")
    endif()
  endforeach()
  if(TARGET libsimple::script_python_plugin AND Python3_STDLIB)
    get_filename_component(studio_python_home "${Python3_STDLIB}" DIRECTORY)
    add_custom_command(
      TARGET studio-script-backends
      POST_BUILD
      COMMAND
        ${CMAKE_COMMAND} "-Dstudio_python_stdlib=${Python3_STDLIB}"
        "-Dstudio_python_home=${studio_python_home}"
        "-Dstudio_python_bin=$<TARGET_FILE_DIR:simple-studio-preview>" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StagePython.cmake"
      VERBATIM)
    install(DIRECTORY "$<TARGET_FILE_DIR:simple-studio-preview>/Lib"
            DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(
      DIRECTORY "$<TARGET_FILE_DIR:simple-studio-preview>/DLLs"
      DESTINATION "${CMAKE_INSTALL_BINDIR}"
      OPTIONAL)
    if(EXISTS "${studio_python_home}/LICENSE.txt")
      install(
        FILES "${studio_python_home}/LICENSE.txt"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simple-studio/licenses/python")
    endif()
  endif()
  add_dependencies(simple-studio-preview studio-script-backends)
endif()

include(cmake/StudioCandidate.cmake)
install(FILES cmake/StudioCandidate.cmake
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simple-studio/cmake")
install(FILES src/replay.py
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simple-studio/src")
studio_configure_test(src/replay.hpp.in generated/replay.hpp)
target_include_directories(simple-studio
                           PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(
  simple-studio
  PRIVATE nlohmann_json::nlohmann_json libsimple::image
          libsimple::native_gui_gpu libsimple::crypto libsimple::ipc)
set_target_properties(
  simple-studio simple-studio-preview
  PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
if(NOT STUDIO_NATIVE_ASSISTANT AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set_property(
    TARGET simple-studio
    APPEND
    PROPERTY INSTALL_RPATH "$ORIGIN/cef-runtime")
endif()
install(TARGETS simple-studio simple-studio-preview
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Resources are compiled by the sibling tool, including in a relocated
# installation.
if(TARGET libsimple::i18n_tool)
  set(studio_stage_tool copy_if_different)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Keep the executable's $ORIGIN at its own build/SDK location for
    # libcore.so.
    set(studio_stage_tool create_symlink)
  endif()
  add_custom_target(
    studio-i18n
    COMMAND
      ${CMAKE_COMMAND} -E ${studio_stage_tool}
      "$<TARGET_FILE:libsimple::i18n_tool>"
      "$<TARGET_FILE_DIR:simple-studio>/simple-i18n${CMAKE_EXECUTABLE_SUFFIX}"
    DEPENDS libsimple::i18n_tool
    VERBATIM)
  add_dependencies(simple-studio studio-i18n)
  if(WIN32)
    install(
      PROGRAMS
        "$<TARGET_FILE_DIR:simple-studio>/simple-i18n${CMAKE_EXECUTABLE_SUFFIX}"
      DESTINATION ${CMAKE_INSTALL_BINDIR})
  endif()
endif()
if(WIN32)
  install(CODE "set(studio_bin [==[$<TARGET_FILE_DIR:simple-studio>]==])
                set(studio_dest [==[${CMAKE_INSTALL_BINDIR}]==])
                set(studio_i18n $<TARGET_EXISTS:libsimple::i18n_tool>)")
  install(SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/InstallRuntime.cmake")
  install(FILES cmake/InstallRuntime.cmake
          DESTINATION "${CMAKE_INSTALL_DATADIR}/simple-studio/cmake")
else()
  if(TARGET libsimple_i18n)
    install(TARGETS libsimple_i18n RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  elseif(TARGET libsimple::i18n_tool)
    install(IMPORTED_RUNTIME_ARTIFACTS libsimple::i18n_tool RUNTIME DESTINATION
            ${CMAKE_INSTALL_BINDIR})
  endif()
  foreach(
    part
    native_gui
    native_gui_script
    native_gui_cef
    native_gui_gpu
    gpu
    runtime
    platform
    ipc
    image
    crypto
    visualization
    reflection
    core
    config
    plugin
    script
    script_backend
    remote
    communication
    canvas_support
    node_graph_support
    dep_avoid
    sqlite
    agent_provider
    agent_bridge
    agent
    network)
    if(TARGET libsimple_${part})
      install(TARGETS libsimple_${part}
              LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
    elseif(TARGET libsimple::${part})
      install(IMPORTED_RUNTIME_ARTIFACTS libsimple::${part} LIBRARY DESTINATION
              ${CMAKE_INSTALL_LIBDIR})
    elseif(TARGET libsimple::libsimple_${part})
      # The SDK exports support libraries with the original CMake target names.
      install(IMPORTED_RUNTIME_ARTIFACTS libsimple::libsimple_${part} LIBRARY
              DESTINATION ${CMAKE_INSTALL_LIBDIR})
    endif()
  endforeach()
endif()
if(NOT STUDIO_LIBSIMPLE_SOURCE_DIR)
  install(DIRECTORY "${libsimple_LICENSE_DIRECTORY}/../"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/simple-studio/licenses")
endif()

if(BUILD_TESTING)
  if(STUDIO_LIBSIMPLE_SOURCE_DIR
     AND TARGET libsimple::native_gui_gpu
     AND TARGET libsimple::volk)
    studio_executable(
      studio-shared-canvas-tests
      "${STUDIO_LIBSIMPLE_SOURCE_DIR}/tests/native_gui/shared_canvas_probe.cpp")
    target_link_libraries(
      studio-shared-canvas-tests
      PRIVATE libsimple::native_gui_gpu libsimple::ipc
              nlohmann_json::nlohmann_json)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      add_test(
        NAME studio_shared_gpu_canvas
        COMMAND
          ${CMAKE_COMMAND} -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
          --unset=WAYLAND_SOCKET $<TARGET_FILE:studio-shared-canvas-tests>)
    else()
      add_test(NAME studio_shared_gpu_canvas COMMAND studio-shared-canvas-tests)
    endif()
    set_tests_properties(studio_shared_gpu_canvas PROPERTIES TIMEOUT 40)
  endif()
  studio_executable(studio-level-preview examples/preview-project/host.cpp)
  target_link_libraries(studio-level-preview PRIVATE studio-preview-host)
  studio_executable(studio-project-tests tests/project_tests.cpp
                    src/project_index.cpp src/project_properties.cpp)
  target_compile_definitions(studio-project-tests
                             PRIVATE JSON_DIAGNOSTIC_POSITIONS=1)
  target_link_libraries(studio-project-tests
                        PRIVATE nlohmann_json::nlohmann_json)
  add_test(
    NAME studio_project_index
    COMMAND studio-project-tests "${CMAKE_CURRENT_SOURCE_DIR}/examples/project"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/project")
  studio_executable(
    studio-design-tests tests/design_tests.cpp src/selection_properties.cpp
    src/design_model.cpp src/project_index.cpp src/design_library.cpp)
  target_link_libraries(studio-design-tests
                        PRIVATE nlohmann_json::nlohmann_json)
  add_test(
    NAME studio_design_commands
    COMMAND studio-design-tests "${CMAKE_CURRENT_SOURCE_DIR}/examples/designer"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/project")
  studio_executable(studio-toolbox-tests tests/toolbox_tests.cpp
                    src/toolbox.cpp)
  add_test(NAME studio_toolbox_alignment
           COMMAND studio-toolbox-tests
                   "${CMAKE_CURRENT_SOURCE_DIR}/ui/StudioIcons.ttf")
  studio_executable(studio-session-edit-tests tests/session_edit_tests.cpp)
  target_include_directories(studio-session-edit-tests PRIVATE src)
  target_compile_definitions(studio-session-edit-tests
                             PRIVATE JSON_DIAGNOSTIC_POSITIONS=1)
  target_link_libraries(studio-session-edit-tests
                        PRIVATE nlohmann_json::nlohmann_json)
  add_test(NAME studio_session_edit COMMAND studio-session-edit-tests)
  studio_executable(studio-artboard-tests tests/artboard_tests.cpp
                    src/artboard_render.cpp src/preview_snapshot.cpp)
  target_compile_definitions(studio-artboard-tests
                             PRIVATE JSON_DIAGNOSTIC_POSITIONS=1)
  target_link_libraries(
    studio-artboard-tests PRIVATE nlohmann_json::nlohmann_json libsimple::image
                                  libsimple::crypto)
  add_test(NAME studio_artboard_settings COMMAND studio-artboard-tests)
  studio_executable(studio-layout-analysis-tests
                    tests/layout_analysis_tests.cpp)
  add_test(NAME studio_layout_analysis COMMAND studio-layout-analysis-tests)
  studio_executable(studio-layout-tests tests/layout_tests.cpp)
  add_test(NAME studio_layout_values COMMAND studio-layout-tests)
  studio_executable(studio-trace-panel-tests tests/trace_panel_tests.cpp
                    src/trace_panel.cpp)
  target_link_libraries(studio-trace-panel-tests PRIVATE libsimple::image)
  add_test(NAME studio_trace_panels COMMAND studio-trace-panel-tests)
  studio_executable(studio-target tests/target.cpp)
  studio_executable(studio-frame-target tests/frame_target.cpp)
  studio_executable(studio-source-target tests/source_target.cpp)
  studio_configure_test(examples/run-project/monitor.py.in monitor.py)
  studio_candidate(
    studio-source-target
    APPLICATION
    studio.source.fixture
    VISUAL_PLAN
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/quality.json"
    BASELINE
    "${CMAKE_CURRENT_BINARY_DIR}/quality-baseline"
    TEST
    "${CMAKE_CURRENT_BINARY_DIR}/monitor.py"
    ARGS
    "{entry}"
    --studio-run)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux"
     AND NOT CMAKE_CROSSCOMPILING
     AND (LIBSIMPLE_PLATFORM_X11 OR TARGET PkgConfig::PLATFORM_X11))
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(
      NAME studio_project_x11
      COMMAND
        xvfb-run -a -s "-screen 0 3000x2000x24 -noreset -dpi 96"
        "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/project_x11.py"
        "$<TARGET_FILE:simple-studio>"
        "${CMAKE_CURRENT_BINARY_DIR}/studio-source-target-$<CONFIG>.studio.json"
    )
    add_test(
      NAME studio_design_x11
      COMMAND
        xvfb-run -a -s "-screen 0 3000x2000x24 -noreset -dpi 96"
        "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/designer_x11.py"
        "$<TARGET_FILE:simple-studio>")
    set_tests_properties(studio_project_x11 studio_design_x11
                         PROPERTIES RESOURCE_LOCK studio_x11 TIMEOUT 180)
  endif()
  if(STUDIO_LIBSIMPLE_SOURCE_DIR AND (WIN32 OR LIBSIMPLE_PLATFORM_X11))
    studio_executable(studio-layout-target tests/layout_target.cpp)
    studio_executable(studio-input-target tests/input_target.cpp)
    target_compile_definitions(
      studio-layout-target
      PRIVATE
        STUDIO_FIXTURE_FONT="${STUDIO_LIBSIMPLE_SOURCE_DIR}/tests/fixtures/fonts/LatoLatin-Regular.ttf"
    )
  endif()
  if(STUDIO_LIBSIMPLE_SOURCE_DIR
     AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
     AND LIBSIMPLE_PLATFORM_X11
     AND NOT CMAKE_CROSSCOMPILING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    studio_executable(studio-record-target tests/record_target.cpp)
    add_dependencies(studio-layout-target libsimple_native_devtools)
    add_test(
      NAME studio_session
      COMMAND
        xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" "${Python3_EXECUTABLE}"
        -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/session.py"
        "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-target>")
    add_dependencies(studio-record-target libsimple_native_devtools)
    add_test(
      NAME studio_record_navigation
      COMMAND
        "${CMAKE_COMMAND}" -E env
        "PYTHONPATH=${STUDIO_LIBSIMPLE_SOURCE_DIR}/tools/automation"
        "STUDIO_DEVTOOLS=$<TARGET_FILE:libsimple_native_devtools>" xvfb-run -a
        -s "-screen 0 1500x1000x24 -dpi 96" "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/record_navigation.py"
        "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-record-target>")
    set_tests_properties(studio_record_navigation PROPERTIES TIMEOUT 70)
    add_test(
      NAME studio_source_navigation
      COMMAND
        xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" "${Python3_EXECUTABLE}"
        -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/source_navigation.py"
        "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-source-target>")
    set_tests_properties(studio_source_navigation PROPERTIES TIMEOUT 60)
    add_test(
      NAME studio_preview_navigation
      COMMAND
        xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" "${Python3_EXECUTABLE}"
        -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/preview_navigation.py"
        "$<TARGET_FILE:simple-studio>"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/quality.json")
    set_tests_properties(studio_preview_navigation PROPERTIES TIMEOUT 50)
    add_test(
      NAME studio_frame_navigation
      COMMAND
        xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" "${Python3_EXECUTABLE}"
        -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/frame_navigation.py"
        "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-frame-target>")
    add_test(
      NAME studio_input_navigation
      COMMAND
        xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" "${Python3_EXECUTABLE}"
        -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/input_navigation.py"
        "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-input-target>")
    add_test(
      NAME studio_layout_navigation
      COMMAND
        xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" "${Python3_EXECUTABLE}"
        -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/layout_navigation.py"
        "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-layout-target>")
    add_test(
      NAME studio_layout_baseline
      COMMAND
        xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" "${Python3_EXECUTABLE}"
        -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/layout_baseline.py"
        "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-layout-target>"
        "$<TARGET_FILE:libsimple_native_devtools>")
    # Concurrent xvfb-run -a launches can select the same display before either
    # server acquires it.
    set_tests_properties(
      studio_session
      studio_layout_baseline
      studio_layout_navigation
      studio_input_navigation
      studio_frame_navigation
      studio_preview_navigation
      studio_source_navigation
      studio_record_navigation
      PROPERTIES RESOURCE_LOCK studio_x11)
    set_tests_properties(
      studio_session studio_layout_baseline studio_layout_navigation
      studio_input_navigation studio_frame_navigation PROPERTIES TIMEOUT 50)
  endif()
endif()

if(WIN32 AND NOT STUDIO_LIBSIMPLE_SOURCE_DIR)
  set(CPACK_GENERATOR ZIP)
  set(CPACK_PACKAGE_NAME "simple-studio")
  set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
  set(CPACK_PACKAGE_CHECKSUM SHA256)
  include(CPack)
endif()

if(STUDIO_LIBSIMPLE_SOURCE_DIR
   AND TARGET libsimple_script_lua
   AND TARGET libsimple_script_python)
  include("${STUDIO_LIBSIMPLE_SOURCE_DIR}/cmake/SimplePlugin.cmake")
  configure_file(
    "${STUDIO_LIBSIMPLE_SOURCE_DIR}/tools/automation/native_gui_automation.py"
    "${CMAKE_CURRENT_BINARY_DIR}/native_gui_automation.py" COPYONLY)
  simple_add_plugin(
    studio_counter_math
    ID
    studio.counter.math
    VERSION
    1.0.0
    SOURCES
    examples/counter/increment.cpp
    LINK_LIBRARIES
    libsimple::script
    libsimple::visualization)
  add_custom_target(
    studio-script-examples ALL
    COMMAND
      ${CMAKE_COMMAND} -E copy_if_different
      "$<TARGET_FILE:libsimple_script_lua>"
      "$<TARGET_FILE:libsimple_script_python>"
      "$<TARGET_FILE_DIR:libsimple_app_host>"
    DEPENDS libsimple_app_host libsimple_script_lua libsimple_script_python
            studio_counter_math)
endif()
if(TARGET studio-script-examples AND TEST studio_design_x11)
  studio_executable(studio-benchmark tests/benchmark.cpp)
  add_test(
    NAME studio_script_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1500x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/script_x11.py"
      "$<TARGET_FILE:libsimple_app_host>" "$<TARGET_FILE:studio_counter_math>")
  set_tests_properties(studio_script_x11 PROPERTIES RESOURCE_LOCK studio_x11
                                                    TIMEOUT 100)
endif()
if(TEST studio_design_x11)
  add_test(
    NAME studio_theme_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1500x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/theme_x11.py"
      "$<TARGET_FILE:simple-studio>"
      "${CMAKE_CURRENT_SOURCE_DIR}/tools/preview_theme.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/examples/ledger")
  set_tests_properties(studio_theme_x11 PROPERTIES RESOURCE_LOCK studio_x11
                                                   TIMEOUT 140)
endif()

studio_executable(studio-author src/author.cpp)
target_link_libraries(studio-author PRIVATE nlohmann_json::nlohmann_json
                                            libsimple::ipc libsimple::crypto)
if(STUDIO_NATIVE_ASSISTANT)
  foreach(target IN ITEMS simple-studio studio-author studio-preview-host)
    target_compile_definitions(${target} PRIVATE STUDIO_MARKDOWN_VIEW=1)
    target_link_libraries(${target} PRIVATE libsimple::native_gui_markdown)
  endforeach()
endif()
add_dependencies(simple-studio studio-author)
if(BUILD_TESTING AND STUDIO_NATIVE_ASSISTANT AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND NOT CMAKE_CROSSCOMPILING AND (LIBSIMPLE_PLATFORM_X11 OR TARGET PkgConfig::PLATFORM_X11))
  add_test(
    NAME studio_markdown_page
    COMMAND xvfb-run -a -s "-screen 0 1660x1030x24" "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/markdown_page.py"
            "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-author>"
            "$<TARGET_FILE:simple-studio-preview>")
  set_tests_properties(studio_markdown_page PROPERTIES TIMEOUT 60)
endif()
if(STUDIO_LIBSIMPLE_SOURCE_DIR AND (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"
                                   ))
  # Export the actual build tree locations for the standalone example builds.
  set(studio_source_targets "")
  foreach(
    part
    core
    reflection
    plugin
    runtime
    script
    script_backend
    platform
    visualization
    native_gui)
    string(
      APPEND
      studio_source_targets
      "add_library(libsimple::${part} SHARED IMPORTED)\nset_target_properties(libsimple::${part} PROPERTIES IMPORTED_LOCATION \"$<TARGET_FILE:libsimple::${part}>\" INTERFACE_INCLUDE_DIRECTORIES \"$<TARGET_PROPERTY:libsimple::${part},INTERFACE_INCLUDE_DIRECTORIES>\")\n"
    )
    if(WIN32)
      string(
        APPEND
        studio_source_targets
        "set_property(TARGET libsimple::${part} PROPERTY IMPORTED_IMPLIB \"$<TARGET_LINKER_FILE:libsimple::${part}>\")\n"
      )
    endif()
  endforeach()
  string(
    APPEND
    studio_source_targets
    "target_link_libraries(libsimple::script INTERFACE libsimple::script_backend)\n"
  )
  file(
    GENERATE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/StudioSource.cmake"
    CONTENT
      "${studio_source_targets}include(\"${STUDIO_LIBSIMPLE_SOURCE_DIR}/cmake/SimplePlugin.cmake\")\n"
  )
endif()
studio_executable(studio-script-editor src/script_editor.cpp)
target_link_libraries(studio-script-editor PRIVATE nlohmann_json::nlohmann_json)
add_dependencies(simple-studio studio-script-editor)
if(STUDIO_NATIVE_ASSISTANT OR TARGET studio-script-examples OR TARGET libsimple::assistant)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  target_compile_definitions(
    simple-studio
    PRIVATE
      STUDIO_BUILD_DIR="$<TARGET_FILE_DIR:simple-studio>"
      STUDIO_PROJECT_TOOL="${CMAKE_CURRENT_SOURCE_DIR}/tools/studio_project.py"
      STUDIO_PYTHON="${Python3_EXECUTABLE}")
endif()
if(BUILD_TESTING
   AND TARGET studio-script-examples
   AND LIBSIMPLE_PLATFORM_WAYLAND
   AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND NOT CMAKE_CROSSCOMPILING)
  set(STUDIO_WAYLAND_INPUT_DRIVER
      ""
      CACHE
        FILEPATH
        "Path to libsimple_native_input_driver to enable the private Sway desktop test"
  )
  if(STUDIO_WAYLAND_INPUT_DRIVER)
    add_test(
      NAME studio_desktop_wayland
      COMMAND
        "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/desktop_wayland.py"
        "${CMAKE_CURRENT_BINARY_DIR}" "${STUDIO_WAYLAND_INPUT_DRIVER}")
    set_tests_properties(studio_desktop_wayland PROPERTIES TIMEOUT 100 LABELS
                                                           "wayland")
  endif()
endif()
if(TARGET studio-script-examples AND TEST studio_design_x11)
  foreach(dpi IN ITEMS 96 192)
    foreach(theme IN ITEMS dark light)
      set(test_name studio_workbench_x11_${dpi}_${theme})
      add_test(
        NAME ${test_name}
        COMMAND
          xvfb-run -a -s "-screen 0 3000x2000x24 -noreset -dpi ${dpi}"
          "${Python3_EXECUTABLE}" -B
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/workbench_x11.py"
          "$<TARGET_FILE:simple-studio>" --dpi ${dpi} --theme ${theme})
      set_tests_properties(
        ${test_name}
        PROPERTIES RESOURCE_LOCK studio_x11 ENVIRONMENT
                   "STUDIO_BUILD=${CMAKE_CURRENT_BINARY_DIR}" TIMEOUT 120)
    endforeach()
  endforeach()
  foreach(language IN ITEMS cpp py lua)
    set(test_name studio_language_server_x11_${language})
    add_test(
      NAME ${test_name}
      COMMAND
        xvfb-run -a -s "-screen 0 1700x1000x24 -noreset -dpi 96"
        "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/language_server_x11.py"
        "$<TARGET_FILE:studio-script-editor>" ${language})
    set_tests_properties(${test_name} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 45
                                                 RESOURCE_LOCK studio_x11)
  endforeach()
  add_test(
    NAME studio_project_tools
    COMMAND
      xvfb-run -a -s "-screen 0 1700x1000x24 -noreset -dpi 96"
      "${CMAKE_COMMAND}" -E env LIBSIMPLE_PLATFORM_BACKEND=x11
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/m4_projects.py")
  add_test(
    NAME studio_ledger_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1700x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/ledger_x11.py")
  add_test(
    NAME studio_live_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1700x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/m4_x11.py")
  add_test(
    NAME studio_live_center_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1700x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/live_center.py")
  add_test(
    NAME studio_live_projects_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1700x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/live_projects.py")
  set_tests_properties(
    studio_project_tools studio_live_x11 studio_ledger_x11
    studio_live_center_x11 studio_live_projects_x11
    PROPERTIES ENVIRONMENT "STUDIO_BUILD=${CMAKE_CURRENT_BINARY_DIR}" TIMEOUT
               160)
  set_tests_properties(
    studio_project_tools studio_live_x11 studio_ledger_x11
    studio_live_center_x11 studio_live_projects_x11 PROPERTIES RESOURCE_LOCK
                                                               studio_x11)
endif()

if(TARGET studio-benchmark)
  add_test(
    NAME studio_regression_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1700x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/m5_regression.py")
  add_test(
    NAME studio_frame_textures
    COMMAND
      xvfb-run -a -s "-screen 0 1500x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/frame_navigation.py"
      "$<TARGET_FILE:simple-studio>" "$<TARGET_FILE:studio-frame-target>")
  set_tests_properties(
    studio_regression_x11 PROPERTIES ENVIRONMENT
                                     "STUDIO_BUILD=${CMAKE_CURRENT_BINARY_DIR}")
  set_tests_properties(
    studio_frame_textures PROPERTIES ENVIRONMENT
                                     "STUDIO_TEST_GL=1;LIBGL_ALWAYS_SOFTWARE=1")
  set_tests_properties(studio_regression_x11 studio_frame_textures
                       PROPERTIES RESOURCE_LOCK studio_x11 TIMEOUT 240)
endif()

if(STUDIO_NATIVE_ASSISTANT OR (TARGET libsimple::assistant AND (WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux"
                                              AND STUDIO_LIBSIMPLE_SOURCE_DIR))))
  if(STUDIO_LIBSIMPLE_SOURCE_DIR)
    set(studio_agent_app
        "${STUDIO_LIBSIMPLE_SOURCE_DIR}/tools/simple-agent/app")
  else()
    set(studio_agent_app
        "$<TARGET_FILE_DIR:libsimple::assistant>/simple-agent/app")
    get_target_property(studio_host libsimple::app_host IMPORTED_LOCATION)
    get_filename_component(studio_sdk_bin "${studio_host}" DIRECTORY)
    file(GLOB studio_backends
         "${studio_sdk_bin}/libsimple/plugins/libsimple.script.*.lsplugin")
    add_custom_target(
      studio-sdk-host
      COMMAND ${CMAKE_COMMAND} -E make_directory
              "${CMAKE_CURRENT_BINARY_DIR}/host"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${studio_host}"
              ${studio_backends} "${CMAKE_CURRENT_BINARY_DIR}/host"
      VERBATIM)
    add_dependencies(simple-studio studio-sdk-host)
    install(PROGRAMS "${studio_host}" ${studio_backends}
                     "$<TARGET_FILE:libsimple::native_devtools>"
                     "$<TARGET_FILE:libsimple::assetpack>" DESTINATION bin)
    install(FILES "${studio_sdk_bin}/../share/libsimple/script/simple.py"
                  "${studio_sdk_bin}/../share/libsimple/script/simple.lua"
            DESTINATION bin/tools)
    install(DIRECTORY "${studio_sdk_bin}/../share/libsimple/licenses"
            DESTINATION share/simple-studio)
    install(
      FILES
        "${studio_sdk_bin}/../share/libsimple/automation/native_gui_automation.py"
      DESTINATION bin/tools)
  endif()
  if(STUDIO_NATIVE_ASSISTANT)
    set_target_properties(studio-author studio-script-editor
      PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
  else()
    if(WIN32)
      add_custom_target(
        studio-assistant
        COMMAND
          ${CMAKE_COMMAND} -E copy_if_different
          "$<TARGET_FILE:libsimple::assistant>" "$<TARGET_FILE_DIR:simple-studio>"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${studio_agent_app}"
                "$<TARGET_FILE_DIR:simple-studio>/simple-agent/app"
        DEPENDS libsimple::assistant
        VERBATIM)
      add_dependencies(simple-studio studio-assistant)
      install(PROGRAMS "$<TARGET_FILE:libsimple::assistant>" DESTINATION bin)
      install(
        DIRECTORY "$<TARGET_FILE_DIR:simple-studio>/simple-agent"
        DESTINATION bin
        PATTERN "__pycache__" EXCLUDE)
    else()
      # Keep the executable beside Studio. libsimple stages its Python UI and SDK
      # index relative to it.
      set_target_properties(
        libsimple_assistant PROPERTIES RUNTIME_OUTPUT_DIRECTORY
                                       "${CMAKE_CURRENT_BINARY_DIR}")
      set_target_properties(
        libsimple_assistant studio-author studio-script-editor
        PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
      add_dependencies(simple-studio libsimple_assistant)
      install(TARGETS libsimple_assistant
              RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
      install(
        DIRECTORY "$<TARGET_FILE_DIR:simple-studio>/simple-agent.d"
        DESTINATION ${CMAKE_INSTALL_BINDIR}
        PATTERN "__pycache__" EXCLUDE)
    endif()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    if(STUDIO_LIBSIMPLE_SOURCE_DIR)
      get_target_property(studio_sdk_index libsimple::assistant
                          LIBSIMPLE_SDK_INDEX)
      set(studio_sdk_dependency libsimple_agent_knowledge)
    else()
      set(studio_sdk_index
          "$<TARGET_FILE_DIR:libsimple::assistant>/simple-agent/sdk.sqlite")
    endif()
    file(
      GLOB_RECURSE
      studio_knowledge_inputs
      CONFIGURE_DEPENDS
      "examples/*.gui"
      "examples/*.cpp"
      "examples/*.lua"
      "examples/*.py"
      "templates/*")
    set(studio_knowledge "${CMAKE_CURRENT_BINARY_DIR}/studio-knowledge.sqlite")
    add_custom_command(
      OUTPUT "${studio_knowledge}"
      COMMAND
        "${Python3_EXECUTABLE}" -B "${studio_agent_app}/knowledge.py"
        "${studio_sdk_index}" "${CMAKE_CURRENT_SOURCE_DIR}" "${studio_knowledge}"
        "${PROJECT_VERSION}" --extend
      DEPENDS ${studio_sdk_dependency} "${studio_sdk_index}"
              "${studio_agent_app}/knowledge.py" README.md docs/assistant.md
              ${studio_knowledge_inputs}
      VERBATIM)
    add_custom_target(studio-knowledge DEPENDS "${studio_knowledge}")
    add_dependencies(simple-studio studio-knowledge)
    install(FILES "${studio_knowledge}" DESTINATION "${CMAKE_INSTALL_BINDIR}")
  endif()
  install(FILES docs/assistant.md
          DESTINATION "${CMAKE_INSTALL_DATADIR}/simple-studio")
  install(TARGETS studio-author studio-script-editor
          RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  if(STUDIO_LIBSIMPLE_SOURCE_DIR)
    install(
      FILES
        "${STUDIO_LIBSIMPLE_SOURCE_DIR}/tools/automation/native_gui_automation.py"
        "${STUDIO_LIBSIMPLE_SOURCE_DIR}/extras/script_python/simple.py"
        "${STUDIO_LIBSIMPLE_SOURCE_DIR}/extras/script_lua/simple.lua"
      DESTINATION "${CMAKE_INSTALL_BINDIR}/tools")
  endif()
  install(
    DIRECTORY ui/project
    DESTINATION "${CMAKE_INSTALL_BINDIR}/ui"
    PATTERN "__pycache__" EXCLUDE)
  install(
    DIRECTORY tools templates examples
    DESTINATION "${CMAKE_INSTALL_BINDIR}"
    PATTERN "__pycache__" EXCLUDE
    PATTERN "*.workspace" EXCLUDE)
  if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(
      NAME studio_candidate_save
      COMMAND
        "${Python3_EXECUTABLE}" -X utf8 -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/candidate_save_tests.py"
        "${CMAKE_CURRENT_BINARY_DIR}")
    add_test(
      NAME studio_agent_review
      COMMAND
        "${Python3_EXECUTABLE}" -X utf8 -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_review.py"
        "${CMAKE_CURRENT_BINARY_DIR}")
  endif()
  if(BUILD_TESTING AND NOT STUDIO_NATIVE_ASSISTANT)
    add_test(
      NAME studio_agent_project
      COMMAND
        "${Python3_EXECUTABLE}" -X utf8 -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_project_flow.py"
        "${CMAKE_CURRENT_BINARY_DIR}")
    add_test(
      NAME studio_agent_knowledge
      COMMAND
        "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_knowledge.py"
        "${CMAKE_CURRENT_BINARY_DIR}")
    add_test(
      NAME studio_agent_launch
      COMMAND
        "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_launch.py"
        "${CMAKE_CURRENT_BINARY_DIR}")
    if(WIN32)
      add_test(NAME studio_project_tools
               COMMAND "${Python3_EXECUTABLE}" -B
                       "${CMAKE_CURRENT_SOURCE_DIR}/tests/m4_projects.py")
      set_tests_properties(
        studio_project_tools
        PROPERTIES
          ENVIRONMENT
          "STUDIO_BUILD=${CMAKE_CURRENT_BINARY_DIR};STUDIO_SDK=${libsimple_DIR};PYTHONUTF8=1"
      )
    endif()
  endif()
endif()

if(BUILD_TESTING
   AND TARGET studio-script-examples
   AND (WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT
                                                         CMAKE_CROSSCOMPILING)))
  studio_executable(studio-offscreen-models tests/offscreen_models.cpp)
  target_link_libraries(
    studio-offscreen-models PRIVATE libsimple::native_gui_script
                                    libsimple::image libsimple::runtime)
  add_dependencies(studio-offscreen-models studio-script-examples)
  foreach(example IN ITEMS counter books)
    foreach(language IN ITEMS lua python)
      if(example STREQUAL "books" AND language STREQUAL "lua")
        continue()
      endif()
      set(test_name studio_offscreen_${example}_${language})
      add_test(
        NAME ${test_name}
        COMMAND
          "${Python3_EXECUTABLE}" -B
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/offscreen_run.py"
          "$<TARGET_FILE:studio-offscreen-models>"
          "$<TARGET_FILE_DIR:libsimple_app_host>" ${language} ${example}
          "${CMAKE_CURRENT_BINARY_DIR}/offscreen")
      set_tests_properties(
        ${test_name}
        PROPERTIES WORKING_DIRECTORY
                   "${CMAKE_CURRENT_SOURCE_DIR}/examples/${example}"
                   ENVIRONMENT_MODIFICATION
                   "PATH=path_list_prepend:${Python3_ROOT_DIR}"
                   TIMEOUT
                   30)
    endforeach()
  endforeach()
  add_executable(studio-script-models examples/counter/host.cpp)
  target_compile_features(studio-script-models PRIVATE cxx_std_23)
  target_link_libraries(studio-script-models PRIVATE libsimple::script
                                                     libsimple::runtime)
  add_dependencies(studio-script-models studio-script-examples)
  libsimple_deploy_runtime(TARGET studio-script-models SEARCH_DIRECTORIES
                           ${STUDIO_RUNTIME_DIRS})
  foreach(language IN ITEMS lua python)
    add_test(NAME studio_model_${language}
             COMMAND studio-script-models
                     "$<TARGET_FILE_DIR:libsimple_app_host>" ${language})
    set_tests_properties(
      studio_model_${language}
      PROPERTIES WORKING_DIRECTORY
                 "${CMAKE_CURRENT_SOURCE_DIR}/examples/counter"
                 ENVIRONMENT_MODIFICATION
                 "PATH=path_list_prepend:${Python3_ROOT_DIR}"
                 TIMEOUT
                 20)
  endforeach()
  add_test(NAME studio_model_tools
           COMMAND "${Python3_EXECUTABLE}" -B
                   "${CMAKE_CURRENT_SOURCE_DIR}/tests/m15_script_acceptance.py")
  set_tests_properties(
    studio_model_tools
    PROPERTIES ENVIRONMENT
               "STUDIO_BUILD=${CMAKE_CURRENT_BINARY_DIR};PYTHONUTF8=1")
endif()
