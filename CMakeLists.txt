cmake_minimum_required(VERSION 3.21)
# VersÃ£o do app: aumente a cada alteraÃ§Ã£o (aparece na barra de status e nas propriedades do .exe).
project(SimpleVideoEditor VERSION 1.1.0 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# runtime estÃ¡tico: um Ãºnico .exe, sem DLLs extras
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# FFmpeg (estÃ¡tico, via vcpkg): leitura de quase todos os formatos e exportaÃ§Ã£o H.264/AAC e FFV1/FLAC
find_package(FFMPEG REQUIRED)

set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)

# version.h e app.rc gerados (o .rc embute as fontes no executÃ¡vel)
set(FONTS_DIR ${CMAKE_SOURCE_DIR}/assets/fonts)
set(ICON_DIR ${CMAKE_SOURCE_DIR}/assets/icon)
configure_file(src/version.h.in ${CMAKE_BINARY_DIR}/generated/version.h @ONLY)
configure_file(src/app.rc.in ${CMAKE_BINARY_DIR}/generated/app.rc @ONLY)

add_executable(SimpleVideoEditor WIN32
    src/main.cpp
    src/App.cpp
    src/AudioEngine.cpp
    src/Media.cpp
    src/Preview.cpp
    src/Export.cpp
    src/Project.cpp
    ${CMAKE_BINARY_DIR}/generated/app.rc
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
)

target_include_directories(SimpleVideoEditor PRIVATE
    src
    ${CMAKE_BINARY_DIR}/generated
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    third_party/miniaudio
    third_party/icons
    ${FFMPEG_INCLUDE_DIRS}
)

target_compile_definitions(SimpleVideoEditor PRIVATE
    NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
    IMGUI_DEFINE_MATH_OPERATORS
)
target_compile_options(SimpleVideoEditor PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8 /W3>)

target_link_directories(SimpleVideoEditor PRIVATE ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(SimpleVideoEditor PRIVATE ${FFMPEG_LIBRARIES} d3d11 dxgi dwmapi comdlg32 ole32 shell32)

# o .rc depende das fontes e da versÃ£o: recompila se algo mudar
set_source_files_properties(${CMAKE_BINARY_DIR}/generated/app.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/generated/version.h;${FONTS_DIR}/Inter-Medium.ttf;${FONTS_DIR}/Inter-SemiBold.ttf;${FONTS_DIR}/fa-solid-900.ttf;${ICON_DIR}/app.ico")

# Teste do motor sem interface (nÃ£o entra no build normal): cmake --build build --target sve_smoke
add_executable(sve_smoke EXCLUDE_FROM_ALL tests/smoke.cpp src/Media.cpp src/Export.cpp src/AudioEngine.cpp)
target_include_directories(sve_smoke PRIVATE src third_party/miniaudio ${FFMPEG_INCLUDE_DIRS})
target_compile_definitions(sve_smoke PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(sve_smoke PRIVATE /utf-8 /W3)
target_link_directories(sve_smoke PRIVATE ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(sve_smoke PRIVATE ${FFMPEG_LIBRARIES})

# VersÃ£o de release sempre atualizada: todo build copia o .exe (arquivo Ãºnico, fontes embutidas) para release/
add_custom_command(TARGET SimpleVideoEditor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/release
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SimpleVideoEditor> ${CMAKE_SOURCE_DIR}/release/SimpleVideoEditor.exe
    COMMENT "Atualizando release/SimpleVideoEditor.exe (v${PROJECT_VERSION})"
)
