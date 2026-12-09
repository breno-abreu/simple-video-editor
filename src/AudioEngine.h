// AudioEngine.h - saída de áudio com miniaudio (WASAPI). Mistura a faixa de áudio e serve de relógio da reprodução.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "Media.h"
#include "Timeline.h"
#include "miniaudio.h"

struct AudioDevice {
    std::string name;
    ma_device_id id{};
    bool isDefault = false;
};

class AudioEngine {
public:
    bool init(std::string& err);
    void shutdown();

    void refreshDevices();
    const std::vector<AudioDevice>& outputs() const { return outputs_; }
    bool openOutput(int index, std::string& err);
    void closeOutput();
    bool outputOpen() const { return playOpen_; }
    const char* backendName() const;

    // A faixa e a lista de mídias são lidas pela thread de áudio: toda ESCRITA nelas deve segurar mutex().
    void setTimeline(const Lane* audio, const std::vector<std::shared_ptr<Source>>* sources) {
        lane_ = audio;
        sources_ = sources;
    }
    std::mutex& mutex() { return mtx_; }

    void setGain(float linear) { gain_.store(linear); }
    void setEnd(int64_t end) { end_.store(end); }  // fim da linha do tempo: a reprodução para ali

    // Transporte
    void play(int64_t from);
    void stop() { playing_.store(false); }
    void seek(int64_t t) { pos_.store(t); }
    bool isPlaying() const { return playing_.load(); }
    int64_t position() const { return pos_.load(); }
    // Sem saída de áudio aberta, a interface avança o relógio por conta própria.
    void advanceClock(int64_t ticks);

    // Medidor: pico desde a última leitura (e zera).
    void takeOutputPeaks(float& l, float& r);

private:
    static void playbackCallback(ma_device* d, void* out, const void* in, ma_uint32 frames);

    ma_context ctx_{};
    bool ctxOk_ = false;
    ma_device play_{};
    bool playOpen_ = false;
    std::vector<AudioDevice> outputs_;

    std::mutex mtx_;
    const Lane* lane_ = nullptr;
    const std::vector<std::shared_ptr<Source>>* sources_ = nullptr;

    std::atomic<float> gain_{1.f};
    std::atomic<bool> playing_{false};
    std::atomic<int64_t> pos_{0}, end_{0};
    std::atomic<float> outPk_[2]{};
};

// Mistura (com ganho) o trecho [from, from+n) da faixa de áudio em 'out' (estéreo intercalado). Sem limitar.
void mixAudio(const Lane& lane, const std::vector<std::shared_ptr<Source>>& sources, float gain, int64_t from, int64_t n,
              float* out);
