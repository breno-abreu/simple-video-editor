#include "Preview.h"

#include <chrono>

void VideoPreview::start() {
    if (running_) return;
    running_ = true;
    th_ = std::thread([this] { run(); });
}

void VideoPreview::stop() {
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (!running_) return;
        running_ = false;
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}

void VideoPreview::setTimeline(const Lane& video, const std::vector<std::shared_ptr<Source>>& sources) {
    {
        std::lock_guard<std::mutex> lk(mtx_);
        lane_ = video;
        sources_ = sources;
        wake_ = true;
    }
    cv_.notify_all();
}

void VideoPreview::setTarget(int64_t t) {
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (t == target_) return;
        target_ = t;
        wake_ = true;
    }
    cv_.notify_all();
}

void VideoPreview::setMaxSize(int w, int h) {
    std::lock_guard<std::mutex> lk(mtx_);
    maxW_ = w;
    maxH_ = h;
}

bool VideoPreview::takeFrame(PreviewFrame& out) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (!hasNew_) return false;
    std::swap(out, ready_);
    hasNew_ = false;
    return true;
}

void VideoPreview::run() {
    std::map<int, std::unique_ptr<VideoDecoder>> decoders;  // um decodificador por mídia (abertos sob demanda)
    std::map<int, uint64_t> lastUse;
    std::set<std::wstring> failed;
    uint64_t useCounter = 0, serial = 0;
    int lastSrc = -2;
    uint64_t lastDecSerial = 0;
    PreviewFrame work;

    for (;;) {
        Lane lane;
        std::vector<std::shared_ptr<Source>> sources;
        int64_t t;
        int mw, mh;
        {
            std::unique_lock<std::mutex> lk(mtx_);
            cv_.wait_for(lk, std::chrono::milliseconds(50), [&] { return !running_ || wake_; });
            if (!running_) break;
            wake_ = false;
            lane = lane_;
            sources = sources_;
            t = target_;
            mw = maxW_;
            mh = maxH_;
        }

        const int idx = TL::at(lane, t);
        const Clip* c = idx >= 0 ? &lane.clips[idx] : nullptr;
        const bool valid = c && c->src >= 0 && c->src < (int)sources.size() && sources[c->src] && sources[c->src]->hasVideo &&
                           !failed.count(sources[c->src]->path);
        if (!valid) {
            if (lastSrc != -1) {  // tela preta
                lastSrc = -1;
                work.black = true;
                work.w = work.h = 0;
                work.serial = ++serial;
                std::lock_guard<std::mutex> lk(mtx_);
                std::swap(work, ready_);
                hasNew_ = true;
            }
            continue;
        }

        auto& dec = decoders[c->src];
        if (!dec) {
            dec = std::make_unique<VideoDecoder>();
            std::string err;
            if (!dec->open(sources[c->src]->path, err)) {
                failed.insert(sources[c->src]->path);
                decoders.erase(c->src);
                continue;
            }
            // no máximo 3 decodificadores abertos ao mesmo tempo
            while (decoders.size() > 3) {
                int oldest = -1;
                uint64_t best = UINT64_MAX;
                for (auto& [k, v] : lastUse)
                    if (k != c->src && decoders.count(k) && v < best) {
                        best = v;
                        oldest = k;
                    }
                if (oldest < 0) break;
                decoders.erase(oldest);
                lastUse.erase(oldest);
                if (oldest == lastSrc) lastSrc = -2;
            }
        }
        lastUse[c->src] = ++useCounter;
        VideoDecoder& d = *decoders[c->src];
        if (!d.seekTo(c->in + (t - c->start))) continue;
        if (c->src == lastSrc && d.currentSerial() == lastDecSerial) continue;  // mesmo quadro de antes
        if (d.toRGBA(mw, mh, work.rgba, work.w, work.h)) {
            lastSrc = c->src;
            lastDecSerial = d.currentSerial();
            work.black = false;
            work.serial = ++serial;
            std::lock_guard<std::mutex> lk(mtx_);
            std::swap(work, ready_);
            hasNew_ = true;
        }
    }
}
