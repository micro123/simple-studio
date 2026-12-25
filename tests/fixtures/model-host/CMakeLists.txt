cmake_minimum_required(VERSION 3.24)
project(model_host LANGUAGES CXX)

find_package(libsimple CONFIG REQUIRED COMPONENTS script runtime)
add_executable(model-host "${COUNTER_DIR}/host.cpp")
target_compile_features(model-host PRIVATE cxx_std_23)
target_link_libraries(model-host PRIVATE libsimple::script libsimple::runtime)
libsimple_deploy_runtime(TARGET model-host)
