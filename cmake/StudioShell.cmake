set(studio_shell
  "${CMAKE_CURRENT_SOURCE_DIR}/ui/Workbench.gui"
  "${CMAKE_CURRENT_SOURCE_DIR}/ui/Workbench.preview.json"
  "${CMAKE_CURRENT_SOURCE_DIR}/ui/Studio.png"
  "${CMAKE_CURRENT_SOURCE_DIR}/ui/StudioIcons.ttf")
add_custom_target(studio-ui
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:simple-studio>/ui"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${studio_shell} "$<TARGET_FILE_DIR:simple-studio>/ui"
  SOURCES ${studio_shell} VERBATIM)
