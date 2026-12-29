set_source_files_properties(
  preview_host.cpp canvas_session.cpp PROPERTIES COMPILE_DEFINITIONS
                                                 JSON_DIAGNOSTIC_POSITIONS=1)
add_library(studio-preview-host STATIC preview_host.cpp canvas_session.cpp
                                       script_session.cpp)
target_compile_features(studio-preview-host PUBLIC cxx_std_23)
target_include_directories(
  studio-preview-host
  PUBLIC .
  PRIVATE ../src)
target_link_libraries(
  studio-preview-host
  PUBLIC libsimple::native_gui libsimple::native_gui_script libsimple::native_gui_gpu
  PRIVATE nlohmann_json::nlohmann_json libsimple::ipc)
if(MSVC)
  target_compile_options(studio-preview-host PRIVATE /utf-8)
endif()
