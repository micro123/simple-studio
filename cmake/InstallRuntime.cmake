# Check a staged or installed tree, independent of developer PATH entries.
cmake_minimum_required(VERSION 3.24)
file(REAL_PATH "${studio_bin}" studio_bin)
foreach(asset Workbench.gui Studio.png StudioIcons.ttf)
  if(NOT EXISTS "${studio_bin}/ui/${asset}")
    message(FATAL_ERROR "Missing Studio UI asset: ${asset}")
  endif()
endforeach()
set(studio_programs "${studio_bin}/simple-studio.exe"
                    "${studio_bin}/simple-studio-preview.exe")
if(EXISTS "${studio_bin}/simple-agent.exe")
  list(APPEND studio_programs "${studio_bin}/simple-agent.exe")
endif()
if(studio_i18n OR EXISTS "${studio_bin}/simple-i18n.exe")
  list(APPEND studio_programs "${studio_bin}/simple-i18n.exe")
endif()
if(POLICY CMP0207)
  cmake_policy(SET CMP0207 NEW)
endif()
file(GLOB studio_script_plugins
     "${studio_bin}/libsimple/plugins/libsimple.script.*.lsplugin")
file(
  GET_RUNTIME_DEPENDENCIES
  EXECUTABLES
  ${studio_programs}
  MODULES
  ${studio_script_plugins}
  DIRECTORIES
  "${studio_bin}"
  PRE_EXCLUDE_REGEXES
  "api-ms-.*"
  "ext-ms-.*"
  POST_EXCLUDE_REGEXES
  [=[.*[\\/][Ww][Ii][Nn][Dd][Oo][Ww][Ss][\\/][Ss][Yy][Ss][Tt][Ee][Mm]32[\\/].*]=]
  RESOLVED_DEPENDENCIES_VAR
  studio_runtime)
foreach(library IN LISTS studio_runtime)
  get_filename_component(directory "${library}" DIRECTORY)
  if(NOT directory STREQUAL studio_bin)
    message(
      FATAL_ERROR
        "Runtime library missing in Studio staging directory: ${library}")
  endif()
endforeach()
if(DEFINED studio_dest)
  file(
    INSTALL
    DESTINATION "${CMAKE_INSTALL_PREFIX}/${studio_dest}"
    TYPE FILE FILES ${studio_runtime})
endif()
