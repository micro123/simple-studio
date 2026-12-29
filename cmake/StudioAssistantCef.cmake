if(WIN32)
  target_sources(simple-studio PRIVATE src/assistant_panel.cpp)
  target_compile_definitions(simple-studio PRIVATE STUDIO_ASSISTANT_BROWSER=1
                                                   STUDIO_ASSISTANT_WEBVIEW2=1)
  target_link_libraries(simple-studio PRIVATE libsimple::native_gui_webview2)
  return()
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  return()
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
target_sources(simple-studio PRIVATE src/assistant_panel.cpp)
target_compile_definitions(simple-studio PRIVATE STUDIO_ASSISTANT_BROWSER=1
                                                 STUDIO_ASSISTANT_CEF=1)
target_link_libraries(simple-studio PRIVATE libsimple::native_gui_cef)
set_property(
  TARGET simple-studio
  APPEND
  PROPERTY BUILD_RPATH "$ORIGIN/cef-runtime")
# The executable directly loads libcef before libc; the adapter also uses that
# instance. INSTALL_RPATH is assigned later by the shell build, append after
# that assignment.
set(studio_cef_runtime "${CMAKE_CURRENT_BINARY_DIR}/cef-runtime")
if(STUDIO_LIBSIMPLE_SOURCE_DIR)
  set(studio_cef_deploy
      "${STUDIO_LIBSIMPLE_SOURCE_DIR}/tools/deploy_cef_runtime.py")
  add_custom_command(
    OUTPUT "${studio_cef_runtime}/.studio-staged"
    COMMAND "${Python3_EXECUTABLE}" "${studio_cef_deploy}" "${CEF_ROOT}"
            "${studio_cef_runtime}"
    COMMAND ${CMAKE_COMMAND} -E touch "${studio_cef_runtime}/.studio-staged"
    DEPENDS "${studio_cef_deploy}" "${CEF_ROOT}/Release/libcef.so"
            "${CEF_ROOT}/Resources/icudtl.dat"
    VERBATIM)
else()
  if(NOT IS_DIRECTORY "${libsimple_CEF_RUNTIME_DIRECTORY}/locales")
    message(
      FATAL_ERROR
        "Set libsimple_CEF_RUNTIME_DIRECTORY to a deployed original CEF runtime"
    )
  endif()
  add_custom_command(
    OUTPUT "${studio_cef_runtime}/.studio-staged"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${libsimple_CEF_RUNTIME_DIRECTORY}" "${studio_cef_runtime}"
    COMMAND ${CMAKE_COMMAND} -E touch "${studio_cef_runtime}/.studio-staged"
    DEPENDS "${libsimple_CEF_RUNTIME_DIRECTORY}/libcef.so"
    VERBATIM)
endif()
add_custom_target(studio-cef-runtime
                  DEPENDS "${studio_cef_runtime}/.studio-staged")
add_dependencies(simple-studio studio-cef-runtime)
install(
  DIRECTORY "${studio_cef_runtime}/"
  DESTINATION "${CMAKE_INSTALL_BINDIR}/cef-runtime"
  PATTERN ".studio-staged" EXCLUDE)

if(BUILD_TESTING
   AND STUDIO_LIBSIMPLE_SOURCE_DIR
   AND LIBSIMPLE_PLATFORM_X11
   AND NOT CMAKE_CROSSCOMPILING)
  add_test(
    NAME studio_assistant_dock_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1440x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/assistant_dock_x11.py"
      "$<TARGET_FILE:simple-studio>" "${STUDIO_LIBSIMPLE_SOURCE_DIR}"
      "${CMAKE_CURRENT_BINARY_DIR}/assistant-dock-artifacts")
  set_tests_properties(studio_assistant_dock_x11
                       PROPERTIES TIMEOUT 150 RESOURCE_LOCK studio_x11)
  add_test(
    NAME studio_assistant_images_x11
    COMMAND
      xvfb-run -a -s "-screen 0 1440x1000x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/assistant_dock_x11.py"
      "$<TARGET_FILE:simple-studio>" "${STUDIO_LIBSIMPLE_SOURCE_DIR}"
      "${CMAKE_CURRENT_BINARY_DIR}/assistant-image-cef-artifacts" --images)
  set_tests_properties(studio_assistant_images_x11
                       PROPERTIES TIMEOUT 180 RESOURCE_LOCK studio_x11)
endif()

set(STUDIO_ASSISTANT_WAYLAND_INPUT_DRIVER
    "${STUDIO_WAYLAND_INPUT_DRIVER}"
    CACHE FILEPATH
          "Native Wayland input driver for private assistant acceptance")
set(STUDIO_ASSISTANT_WAYLAND_COMPOSITOR
    ""
    CACHE FILEPATH
          "Hardware-capable private Wayland compositor for GPU Studio tests")
set(STUDIO_ASSISTANT_WAYLAND_CONTROLLER
    ""
    CACHE FILEPATH "Controller for the private Wayland compositor")
if(BUILD_TESTING
   AND STUDIO_LIBSIMPLE_SOURCE_DIR
   AND LIBSIMPLE_PLATFORM_WAYLAND
   AND STUDIO_ASSISTANT_WAYLAND_INPUT_DRIVER
   AND STUDIO_ASSISTANT_WAYLAND_COMPOSITOR
   AND STUDIO_ASSISTANT_WAYLAND_CONTROLLER)
  add_test(
    NAME studio_assistant_dock_wayland
    COMMAND
      xvfb-run -a -s "-screen 0 2000x1400x24 -noreset -dpi 96"
      "${Python3_EXECUTABLE}" -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/assistant_dock_x11.py"
      "$<TARGET_FILE:simple-studio>" "${STUDIO_LIBSIMPLE_SOURCE_DIR}"
      "${CMAKE_CURRENT_BINARY_DIR}/assistant-wayland-artifacts" --wayland
      --input-driver "${STUDIO_ASSISTANT_WAYLAND_INPUT_DRIVER}" --compositor
      "${STUDIO_ASSISTANT_WAYLAND_COMPOSITOR}" --controller
      "${STUDIO_ASSISTANT_WAYLAND_CONTROLLER}")
  set_tests_properties(
    studio_assistant_dock_wayland PROPERTIES TIMEOUT 150 RESOURCE_LOCK
                                             studio_x11 LABELS wayland)
endif()
