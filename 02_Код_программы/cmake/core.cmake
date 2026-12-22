add_library(svg_core STATIC
    third_party/miniz/miniz.c
    src/svg_config.cpp
    src/svg_dsp.cpp
    src/svg_predictor.cpp
    src/svg_simulator.cpp
    src/svg_loaders.cpp
)

target_include_directories(svg_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz"
)

target_compile_features(svg_core PUBLIC cxx_std_20)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(
        src/svg_config.cpp
        src/svg_dsp.cpp
        src/svg_predictor.cpp
        src/svg_simulator.cpp
        src/svg_loaders.cpp
        PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Wpedantic"
    )
    set_source_files_properties(
        third_party/miniz/miniz.c
        PROPERTIES COMPILE_OPTIONS "-w"
    )
elseif(MSVC)
    set_source_files_properties(
        src/svg_config.cpp
        src/svg_dsp.cpp
        src/svg_predictor.cpp
        src/svg_simulator.cpp
        src/svg_loaders.cpp
        PROPERTIES COMPILE_OPTIONS "/W4;/utf-8"
    )
endif()
