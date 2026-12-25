# Generate a local, config-specific launch description from an existing executable target.
function(studio_candidate target)
  cmake_parse_arguments(PARSE_ARGV 1 run "" "APPLICATION;ENDPOINT;TEST;SDK;VERSION;VISUAL_PLAN;BASELINE" "ARGS;ENVIRONMENT")
  if(NOT run_ENDPOINT)
    set(run_ENDPOINT "native-gui")
  endif()
  if(NOT run_VERSION)
    set(run_VERSION "${PROJECT_VERSION}")
  endif()
  if(NOT run_SDK AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # ELF candidates load the linked SDK via RUNPATH, not a sibling DLL.
    set(run_SDK "$<TARGET_FILE:libsimple::native_gui>")
  elseif(NOT run_SDK)
    set(run_SDK "$<TARGET_FILE_DIR:${target}>/$<TARGET_FILE_NAME:libsimple::native_gui>")
  endif()
  if(NOT run_APPLICATION OR NOT IS_ABSOLUTE "${run_TEST}")
    message(FATAL_ERROR "studio_candidate requires APPLICATION and an absolute TEST path")
  endif()
  string(REPLACE "\\" "/" run_TEST "${run_TEST}")
  string(REPLACE "\\" "/" run_SDK "${run_SDK}")
  set(args "[]")
  set(index 0)
  foreach(arg IN LISTS run_ARGS)
    string(REPLACE "\\" "\\\\" arg "${arg}")
    string(REPLACE "\"" "\\\"" arg "${arg}")
    string(JSON args SET "${args}" ${index} "\"${arg}\"")
    math(EXPR index "${index}+1")
  endforeach()
  set(environment "{}")
  foreach(pair IN LISTS run_ENVIRONMENT)
    if(NOT pair MATCHES "^([A-Za-z_][A-Za-z0-9_]*)=(.*)$")
      message(FATAL_ERROR "studio_candidate ENVIRONMENT requires NAME=value entries")
    endif()
    set(key "${CMAKE_MATCH_1}")
    string(REPLACE "\\" "\\\\" value "${CMAKE_MATCH_2}")
    string(REPLACE "\"" "\\\"" value "${value}")
    string(JSON environment SET "${environment}" "${key}" "\"${value}\"")
  endforeach()
  set(visual "")
  if(run_VISUAL_PLAN OR run_BASELINE)
    if(NOT run_VISUAL_PLAN OR NOT run_BASELINE)
      message(FATAL_ERROR "Specify VISUAL_PLAN and BASELINE together")
    endif()
    string(REPLACE "\\" "/" run_VISUAL_PLAN "${run_VISUAL_PLAN}")
    string(REPLACE "\\" "/" run_BASELINE "${run_BASELINE}")
    set(visual ",\n  \"visual\": {\"plan\": \"${run_VISUAL_PLAN}\", \"baseline\": \"${run_BASELINE}\"}")
  endif()
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${target}-$<CONFIG>.studio.json"
    CONTENT "{
  \"cmake\": \"${CMAKE_COMMAND}\",
  \"build\": \"${CMAKE_BINARY_DIR}\",
  \"config\": \"$<CONFIG>\",
  \"target\": \"${target}\",
  \"executable\": \"$<TARGET_FILE:${target}>\",
  \"version\": \"${run_VERSION}\",
  \"sdk\": \"${run_SDK}\",
  \"application\": \"${run_APPLICATION}\",
  \"endpoint\": \"${run_ENDPOINT}\",
  \"args\": ${args},
  \"environment\": ${environment},
  \"test\": \"${run_TEST}\"${visual}
}
")
endfunction()

# Use the same standalone Python replay program as Studio's D7 recorder.
function(studio_configure_test template output)
  get_filename_component(replay "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/replay.py" ABSOLUTE)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${replay}")
  file(READ "${replay}" STUDIO_REPLAY)
  configure_file("${template}" "${output}" @ONLY)
endfunction()
