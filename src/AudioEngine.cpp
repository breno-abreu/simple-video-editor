#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
void atomicMax(std::atomic<float>& a, float v) {
    float cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
    }
}
}  // namespace

void mixAudio(const Lane& lane, const std::vector<std::shared_ptr<Source>>& sources, float gain, int64_t from, int64_t n,
              float* out) {
    std::memset(out, 0, (size_t)n * kChannels * sizeof(float));
    const int64_t to = from + n;
    for (const Clip& c : lane.clips) {
        if (c.end() <= from) continue;
        if (c.start >= to) break;
        if (c.src < 0 || c.src >= (int)sources.size() || !sources[c.src]) continue;
        const Source& s = *sources[c.src];
        const int64_t a = std::max(from, c.start), b = std::min(to, c.end());
        const int64_t frames = s.pcmFrames();
        for (int64_t t = a; t < b; ++t) {
            const int64_t sf = c.in + (t - c.start);
            if (sf < 0 || sf >= frames) continue;
            const float* p = s.pcm.data() + sf * kChannels;
            float* o = out + (t - from) * kChannels;
            o[0] = p[0] * gain;
            o[1] = p[1] * gain;
        }
    }
}

bool AudioEngine::init(std::string& err) {
    if (ma_context_init(nullptr, 0, nullptr, &ctx_) != MA_SUCCESS) {
        err = "Falha ao inicializar o sistema de áudio.";
        return false;
    }
    ctxOk_ = true;
    refreshDevices();
    return true;
}

void AudioEngine::shutdown() {
    closeOutput();
    if (ctxOk_) ma_context_uninit(&ctx_);
    ctxOk_ = false;
}

const char* AudioEngine::backendName() const { return ctxOk_ ? ma_get_backend_name(ctx_.backend) : "-"; }

void AudioEngine::refreshDevices() {
    ma_device_info *pb = nullptr, *cp = nullptr;
    ma_uint32 pbc = 0, cpc = 0;
    if (!ctxOk_ || ma_context_get_devices(&ctx_, &pb, &pbc, &cp, &cpc) != MA_SUCCESS) return;
    outputs_.clear();
    for (ma_uint32 i = 0; i < pbc; ++i) outputs_.push_back({pb[i].name, pb[i].id, pb[i].isDefault != 0});
}

bool AudioEngine::openOutput(int index, std::string& err) {
    closeOutput();
    if (index < 0 || index >= (int)outputs_.size()) return false;
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.pDeviceID = &outputs_[index].id;
    c.playback.format = ma_format_f32;
    c.playback.channels = kChannels;
    c.sampleRate = kSampleRate;
    c.periodSizeInMilliseconds = 10;
    c.dataCallback = &AudioEngine::playbackCallback;
    c.pUserData = this;
    if (ma_device_init(&ctx_, &c, &play_) != MA_SUCCESS) {
        err = "Não foi possível abrir a saída: " + outputs_[index].name;
        return false;
    }
    if (ma_device_start(&play_) != MA_SUCCESS) {
        ma_device_uninit(&play_);
        err = "Não foi possível iniciar a saída: " + outputs_[index].name;
        return false;
    }
    playOpen_ = true;
    return true;
}

void AudioEngine::closeOutput() {
    if (playOpen_) ma_device_uninit(&play_);
    playOpen_ = false;
}

void AudioEngine::play(int64_t from) {
    pos_.store(from);
    playing_.store(true);
}

void AudioEngine::advanceClock(int64_t ticks) {
    if (!playing_.load() || playOpen_) return;
    int64_t np = pos_.load() + ticks;
    if (np >= end_.load()) {
        np = std::max(end_.load(), pos_.load());
        playing_.store(false);
    }
    pos_.store(np);
}

void AudioEngine::takeOutputPeaks(float& l, float& r) {
    l = outPk_[0].exchange(0.f);
    r = outPk_[1].exchange(0.f);
}

void AudioEngine::playbackCallback(ma_device* d, void* out, const void*, ma_uint32 frames) {
    auto* self = static_cast<AudioEngine*>(d->pUserData);
    float* o = static_cast<float*>(out);
    std::memset(o, 0, frames * kChannels * sizeof(float));
    if (!self->playing_.load() || !self->lane_ || !self->sources_) return;

    const int64_t p0 = self->pos_.load();
    {
        std::unique_lock<std::mutex> lk(self->mtx_, std::try_to_lock);
        if (lk.owns_lock()) {  // se a interface está editando, este bloco sai em silêncio (mas o tempo anda)
            mixAudio(*self->lane_, *self->sources_, self->gain_.load(std::memory_order_relaxed), p0, frames, o);
            float pl = 0.f, pr = 0.f;
            for (ma_uint32 i = 0; i < frames; ++i) {
                pl = std::max(pl, std::fabs(o[i * 2]));
                pr = std::max(pr, std::fabs(o[i * 2 + 1]));
                o[i * 2] = std::clamp(o[i * 2], -1.f, 1.f);
                o[i * 2 + 1] = std::clamp(o[i * 2 + 1], -1.f, 1.f);
            }
            atomicMax(self->outPk_[0], pl);
            atomicMax(self->outPk_[1], pr);
        }
    }
    const int64_t end = self->end_.load();
    int64_t np = p0 + frames;
    if (np >= end) {
        np = std::max(end, p0);
        self->playing_.store(false);
    }
    // só avança se ninguém mexeu na posição durante este bloco (ex.: clique na régua)
    int64_t expected = p0;
    self->pos_.compare_exchange_strong(expected, np);
}
