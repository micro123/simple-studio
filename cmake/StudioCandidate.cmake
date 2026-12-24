# Generate a local, config-specific launch description from an existing executable target.
function(studio_candidate target)
  cmake_parse_arguments(PARSE_ARGV 1 run "" "APPLICATION;ENDPOINT;TEST;SDK;VERSION" "ARGS")
  if(NOT run_ENDPOINT)
    set(run_ENDPOINT "native-gui")
  endif()
  if(NOT run_VERSION)
    set(run_VERSION "${PROJECT_VERSION}")
  endif()
  if(NOT run_SDK)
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
  \"test\": \"${run_TEST}\"
}
")
endfunction()
