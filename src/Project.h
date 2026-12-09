// Project.h - arquivo de projeto (.svproj, texto UTF-8) e diálogos de arquivo do Windows.
// O projeto guarda só os caminhos das mídias, os clipes e os ajustes: os vídeos continuam onde estão.
#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "Image.h"
#include "Timeline.h"

struct ProjectData {
    std::vector<std::wstring> sources;  // caminhos das mídias, na ordem dos índices usados pelos clipes
    Lane video, audio;
    int width = 0, height = 0, fpsNum = 30, fpsDen = 1;
    int rotation = 0;
    float gainDb = 0.f;
    VideoAdjust adjust;
    std::wstring lutPath;  // LUT 3D (.cube) aplicada no vídeo, ou vazio
    std::string outputName;
    int64_t playhead = 0;
    double viewStart = 0.0, ticksPerPixel = 2000.0;
};

namespace Project {

bool save(const std::wstring& path, const ProjectData& p, std::string& err);
bool load(const std::wstring& path, ProjectData& p, std::string& err);

// Diálogos nativos. 'filter' usa o formato do Win32 ("Nome\0*.ext\0...\0"). Vazio = cancelado.
std::wstring openDialog(HWND owner, const std::wstring& filter, const wchar_t* title = nullptr);
std::vector<std::wstring> openMultiDialog(HWND owner, const std::wstring& filter, const wchar_t* title = nullptr);
std::wstring saveDialog(HWND owner, const std::wstring& filter, const wchar_t* defExt, const std::wstring& initialName);
// Escolha de pasta (janela moderna do Windows). 'start' = pasta inicial (pode ser vazia).
std::wstring folderDialog(HWND owner, const wchar_t* title, const std::wstring& start);

// Filtro com todos os formatos de mídia aceitos.
std::wstring mediaFilter();

}  // namespace Project
