cmake_minimum_required(VERSION 3.24)
project(studio_consumer VERSION 1.0 LANGUAGES CXX)

find_package(libsimple CONFIG REQUIRED COMPONENTS native_gui)
include("${STUDIO_DIR}/cmake/StudioCandidate.cmake")

add_executable(studio-source-target source_target.cpp)
target_compile_features(studio-source-target PRIVATE cxx_std_23)
target_compile_options(studio-source-target PRIVATE /utf-8)
target_link_libraries(studio-source-target PRIVATE libsimple::native_gui)
libsimple_deploy_runtime(TARGET studio-source-target)
studio_configure_test(monitor.py.in monitor.py)
studio_candidate(studio-source-target APPLICATION studio.source.fixture
                 TEST "${CMAKE_CURRENT_BINARY_DIR}/monitor.py" ARGS "{entry}" --studio-run)
