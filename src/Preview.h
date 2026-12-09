// Preview.h - thread que decodifica o quadro de vídeo do instante atual para a pré-visualização.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "Media.h"
#include "Timeline.h"

struct PreviewFrame {
    std::vector<uint8_t> rgba;  // já com a orientação do arquivo (sem a rotação do projeto nem os ajustes)
    int w = 0, h = 0;
    bool black = true;          // nenhum clipe de vídeo neste instante
    uint64_t serial = 0;
};

class VideoPreview {
public:
    ~VideoPreview() { stop(); }
    void start();
    void stop();

    // Cópia da faixa de vídeo e da lista de mídias (chamar sempre que mudarem).
    void setTimeline(const Lane& video, const std::vector<std::shared_ptr<Source>>& sources);
    void setTarget(int64_t t);
    void setMaxSize(int w, int h);
    // Se há quadro novo desde a última chamada, troca o conteúdo com 'out' e devolve true.
    bool takeFrame(PreviewFrame& out);

private:
    void run();

    std::thread th_;
    std::mutex mtx_;
    std::condition_variable cv_;
    bool running_ = false, wake_ = false;

    // protegido por mtx_
    Lane lane_;
    std::vector<std::shared_ptr<Source>> sources_;
    int64_t target_ = 0;
    int maxW_ = 1280, maxH_ = 1280;
    PreviewFrame ready_;
    bool hasNew_ = false;
};
