// Export.h - exportação do projeto: MP4 (H.264 + AAC) ou sem perdas (FFV1 + FLAC em MKV).
#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "Image.h"
#include "Media.h"
#include "Timeline.h"

enum ExportFormat { kExportMp4 = 0, kExportLossless = 1 };

struct ExportJob {
    std::wstring path;
    int format = kExportMp4;
    Lane video, audio;
    std::vector<std::shared_ptr<Source>> sources;
    VideoAdjust adjust;
    std::shared_ptr<const Lut3D> cube;  // LUT 3D opcional
    int rotation = 0;           // rotação do projeto (graus, sentido horário)
    int width = 0, height = 0;  // tamanho do projeto antes da rotação (= vídeo original)
    int fpsNum = 30, fpsDen = 1;
    float gain = 1.f;
};

namespace Exporter {
// Roda na thread de exportação. progress vai de 0 a 1; cancel interrompe (o arquivo incompleto é apagado).
bool run(const ExportJob& job, std::atomic<float>* progress, const std::atomic<bool>* cancel, std::string& err);
// Tamanho final do vídeo (já girado e com largura/altura pares).
void outputSize(const ExportJob& job, int& w, int& h);
}  // namespace Exporter
