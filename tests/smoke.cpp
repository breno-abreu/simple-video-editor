// smoke.cpp - teste rápido do motor (sem interface): importa, edita, exporta e relê o resultado.
// Uso: sve_smoke <vídeo> <pasta de saída>
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>

#include "Export.h"
#include "Media.h"

namespace fs = std::filesystem;

static void info(const char* tag, const Source& s) {
    std::printf("%s: video=%d audio=%d %dx%d rot=%d fps=%d/%d dur=%.3fs pcm=%.3fs thumbs=%zu (%s/%s)\n", tag, s.hasVideo,
                s.hasAudio, s.width, s.height, s.srcRot, s.fpsNum, s.fpsDen, s.duration / 48000.0, s.pcmFrames() / 48000.0,
                s.thumbTimes.size(), s.videoCodec.c_str(), s.audioCodec.c_str());
}

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) {
        std::printf("uso: sve_smoke <video> <pasta>\n");
        return 2;
    }
    auto src = std::make_shared<Source>();
    std::string err;
    auto t0 = std::chrono::steady_clock::now();
    if (!Media::import(argv[1], *src, nullptr, nullptr, err)) {
        std::printf("FALHA import: %s\n", err.c_str());
        return 1;
    }
    std::printf("import em %.2fs\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    info("entrada", *src);

    // decodificador: busca para frente e para trás
    VideoDecoder d;
    if (!d.open(argv[1], err)) {
        std::printf("FALHA decoder: %s\n", err.c_str());
        return 1;
    }
    for (double sec : {0.0, 2.5, 1.0, 0.04}) {
        std::vector<uint8_t> img;
        int w = 0, h = 0;
        bool ok = d.seekTo((int64_t)(sec * 48000)) && d.toRGBA(640, 640, img, w, h);
        std::printf("seek %.2fs -> quadro %.3fs ok=%d %dx%d\n", sec, d.currentTime() / 48000.0, ok, w, h);
    }

    // linha do tempo: clipe inteiro, divide no meio de 1 s a 2 s e apaga com "ripple"
    ExportJob job;
    job.sources = {src};
    const int64_t len = std::min<int64_t>(src->duration, 48000 * 6);
    job.video.clips = {Clip{0, 0, 0, len}};
    job.audio.clips = {Clip{0, 0, 0, len}};
    TL::erase(job.video, 48000, 96000, true);
    TL::erase(job.audio, 48000, 96000, true);
    std::printf("faixa de vídeo: %zu clipes, fim %.3fs\n", job.video.clips.size(), job.video.end() / 48000.0);
    job.width = src->width;
    job.height = src->height;
    job.fpsNum = src->fpsNum;
    job.fpsDen = src->fpsDen;
    job.rotation = 90;
    job.adjust.exposure = 0.3f;
    job.adjust.contrast = 20.f;
    job.gain = 1.f;
    job.adjust.saturation = -40.f;
    job.adjust.temperature = 30.f;
    job.adjust.tint = -20.f;
    if (argc > 3) {  // LUT 3D opcional
        auto cube = std::make_shared<Lut3D>();
        if (!Img::loadCube(argv[3], *cube, err)) {
            std::printf("FALHA LUT: %s\n", err.c_str());
            return 1;
        }
        std::printf("LUT %d pontos\n", cube->n);
        job.cube = cube;
    }
    // "mover tudo" para antes do 0: o primeiro 0,5 s fica escondido
    for (Lane* l : {&job.video, &job.audio})
        for (Clip& c : l->clips) c.start -= 24000;

    for (int fmt : {kExportMp4, kExportLossless}) {
        job.format = fmt;
        job.path = (fs::path(argv[2]) / (fmt == kExportMp4 ? L"saida.mp4" : L"saida.mkv")).wstring();
        std::atomic<float> prog{0.f};
        t0 = std::chrono::steady_clock::now();
        if (!Exporter::run(job, &prog, nullptr, err)) {
            std::printf("FALHA export %d: %s\n", fmt, err.c_str());
            return 1;
        }
        std::printf("export %s em %.2fs, %.1f MB\n", fmt == kExportMp4 ? "MP4" : "MKV",
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(),
                    fs::file_size(job.path) / 1048576.0);
        Source back;
        if (!Media::import(job.path, back, nullptr, nullptr, err)) {
            std::printf("FALHA relendo: %s\n", err.c_str());
            return 1;
        }
        info("  relido", back);
    }
    std::printf("OK\n");
    return 0;
}
