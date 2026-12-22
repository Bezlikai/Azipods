add_executable(AzipodGuard WIN32
    src/azipod_sim.cpp
    src/azipod_io.cpp
    src/ui_help.cpp
    src/ui_theme.cpp
    src/ui_azipod_art.cpp
    src/ui_views.cpp
    src/ui_plots.cpp
    src/main_modern.cpp
)

target_link_libraries(AzipodGuard PRIVATE svg_core)

target_include_directories(AzipodGuard PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

if(MINGW)
    target_compile_options(AzipodGuard PRIVATE -Wall -Wextra -O2 -finput-charset=UTF-8 -fexec-charset=UTF-8)
    target_link_options(AzipodGuard PRIVATE
        -municode
        -mwindows
        -static
        -static-libgcc
        -static-libstdc++
    )
    target_link_libraries(AzipodGuard PRIVATE
        user32
        gdi32
        gdiplus
        msimg32
        comctl32
        comdlg32
        shell32
        ole32
    )
elseif(MSVC)
    target_compile_options(AzipodGuard PRIVATE /W4 /utf-8)
endif()

