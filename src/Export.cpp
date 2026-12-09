#include "Export.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>

#include "AudioEngine.h"  // mixAudio

namespace {

struct Enc {
    AVCodecContext* ctx = nullptr;
    AVStream* st = nullptr;
};

// Entrega ao arquivo todos os pacotes que o codificador já tem prontos.
bool drain(AVFormatContext* oc, Enc& e, AVPacket* pkt, std::string& err) {
    for (;;) {
        int r = avcodec_receive_packet(e.ctx, pkt);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
        if (r < 0) {
            err = "Falha ao codificar (" + Media::avError(r) + ").";
            return false;
        }
        av_packet_rescale_ts(pkt, e.ctx->time_base, e.st->time_base);
        pkt->stream_index = e.st->index;
        r = av_interleaved_write_frame(oc, pkt);
        if (r < 0) {
            err = "Falha ao gravar o arquivo (" + Media::avError(r) + ").";
            return false;
        }
    }
}

}  // namespace

void Exporter::outputSize(const ExportJob& job, int& w, int& h) {
    const bool swap = job.rotation == 90 || job.rotation == 270;
    w = swap ? job.height : job.width;
    h = swap ? job.width : job.height;
    if (job.format == kExportMp4) {  // H.264 4:2:0 precisa de largura e altura pares
        w &= ~1;
        h &= ~1;
    }
}

bool Exporter::run(const ExportJob& job, std::atomic<float>* progress, const std::atomic<bool>* cancel, std::string& err) {
    const bool mp4 = job.format == kExportMp4;
    const int W0 = job.width, H0 = job.height;
    int W, H;
    outputSize(job, W, H);
    const int64_t total = std::max(job.video.end(), job.audio.end());
    if (W0 < 2 || H0 < 2 || W < 2 || H < 2) {
        err = "Tamanho de vídeo inválido.";
        return false;
    }
    if (total <= 0) {
        err = "Não há nada para exportar.";
        return false;
    }
    const std::string path = Media::toUtf8(job.path);

    AVFormatContext* oc = nullptr;
    Enc v, a;
    AVPacket* pkt = av_packet_alloc();
    AVFrame *vf = av_frame_alloc(), *af = av_frame_alloc();
    SwsContext* sws = nullptr;
    bool ok = false;
    std::map<int, std::unique_ptr<VideoDecoder>> decs;

    auto fail = [&](const std::string& m) {
        err = m;
        return false;
    };
    auto body = [&]() -> bool {
        if (avformat_alloc_output_context2(&oc, nullptr, mp4 ? "mp4" : "matroska", path.c_str()) < 0 || !oc)
            return fail("Não foi possível criar o arquivo de saída.");

        // ---------- vídeo ----------
        const AVCodec* vc = mp4 ? avcodec_find_encoder_by_name("libx264") : avcodec_find_encoder(AV_CODEC_ID_FFV1);
        if (!vc && mp4) vc = avcodec_find_encoder(AV_CODEC_ID_H264);
        if (!vc) return fail("Codificador de vídeo indisponível.");
        v.ctx = avcodec_alloc_context3(vc);
        v.ctx->width = W;
        v.ctx->height = H;
        v.ctx->time_base = AVRational{job.fpsDen, job.fpsNum};
        v.ctx->framerate = AVRational{job.fpsNum, job.fpsDen};
        v.ctx->sample_aspect_ratio = AVRational{1, 1};
        v.ctx->thread_count = 0;
        if (mp4) {
            v.ctx->pix_fmt = AV_PIX_FMT_YUV420P;
            v.ctx->color_range = AVCOL_RANGE_MPEG;
            v.ctx->colorspace = AVCOL_SPC_BT709;
            v.ctx->color_primaries = AVCOL_PRI_BT709;
            v.ctx->color_trc = AVCOL_TRC_BT709;
            v.ctx->gop_size = std::max(1, (int)std::lround(2.0 * job.fpsNum / job.fpsDen));
            av_opt_set(v.ctx->priv_data, "crf", "18", 0);  // qualidade alta, visualmente sem perdas
            av_opt_set(v.ctx->priv_data, "preset", "medium", 0);
        } else {
            v.ctx->pix_fmt = AV_PIX_FMT_BGR0;  // RGB: guarda exatamente os pixels renderizados
            v.ctx->level = 3;
            v.ctx->gop_size = 1;
            av_opt_set(v.ctx->priv_data, "slicecrc", "1", 0);
            v.ctx->slices = 16;  // 4x4 fatias: codifica em paralelo
        }
        if (oc->oformat->flags & AVFMT_GLOBALHEADER) v.ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        int r = avcodec_open2(v.ctx, vc, nullptr);
        if (r < 0) return fail("Falha ao abrir o codificador de vídeo (" + Media::avError(r) + ").");
        v.st = avformat_new_stream(oc, nullptr);
        avcodec_parameters_from_context(v.st->codecpar, v.ctx);
        v.st->time_base = v.ctx->time_base;
        v.st->avg_frame_rate = v.ctx->framerate;

        // ---------- áudio ----------
        const AVCodec* acodec = avcodec_find_encoder(mp4 ? AV_CODEC_ID_AAC : AV_CODEC_ID_FLAC);
        if (!acodec) return fail("Codificador de áudio indisponível.");
        a.ctx = avcodec_alloc_context3(acodec);
        a.ctx->sample_rate = kSampleRate;
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        av_channel_layout_copy(&a.ctx->ch_layout, &stereo);
        a.ctx->time_base = AVRational{1, kSampleRate};
        if (mp4) {
            a.ctx->sample_fmt = AV_SAMPLE_FMT_FLTP;
            a.ctx->bit_rate = 256000;
        } else {
            a.ctx->sample_fmt = AV_SAMPLE_FMT_S32;
            a.ctx->bits_per_raw_sample = 24;
        }
        if (oc->oformat->flags & AVFMT_GLOBALHEADER) a.ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        r = avcodec_open2(a.ctx, acodec, nullptr);
        if (r < 0) return fail("Falha ao abrir o codificador de áudio (" + Media::avError(r) + ").");
        a.st = avformat_new_stream(oc, nullptr);
        avcodec_parameters_from_context(a.st->codecpar, a.ctx);
        a.st->time_base = a.ctx->time_base;
        const int frameSize = a.ctx->frame_size > 0 ? a.ctx->frame_size : 4096;

        if (!(oc->oformat->flags & AVFMT_NOFILE)) {
            r = avio_open(&oc->pb, path.c_str(), AVIO_FLAG_WRITE);
            if (r < 0) return fail("Não foi possível gravar em \"" + path + "\" (" + Media::avError(r) + ").");
        }
        AVDictionary* mo = nullptr;
        if (mp4) av_dict_set(&mo, "movflags", "+faststart", 0);  // abre rápido em players e na web
        r = avformat_write_header(oc, &mo);
        av_dict_free(&mo);
        if (r < 0) return fail("Falha ao iniciar o arquivo (" + Media::avError(r) + ").");

        // ---------- quadros ----------
        vf->format = v.ctx->pix_fmt;
        vf->width = W;
        vf->height = H;
        if (av_frame_get_buffer(vf, 0) < 0) return fail("Memória insuficiente.");
        af->format = a.ctx->sample_fmt;
        av_channel_layout_copy(&af->ch_layout, &a.ctx->ch_layout);
        af->sample_rate = kSampleRate;
        af->nb_samples = frameSize;
        if (av_frame_get_buffer(af, 0) < 0) return fail("Memória insuficiente.");

        sws = sws_getContext(W, H, AV_PIX_FMT_RGBA, W, H, v.ctx->pix_fmt, SWS_BICUBIC, nullptr, nullptr, nullptr);
        if (!sws) return fail("Falha na conversão de cores.");
        if (mp4)
            sws_setColorspaceDetails(sws, sws_getCoefficients(SWS_CS_ITU709), 1, sws_getCoefficients(SWS_CS_ITU709), 0, 0,
                                     1 << 16, 1 << 16);

        Img::ColorPipe pipe;
        Img::prepare(job.adjust, job.cube.get(), pipe);
        const bool neutral = !Img::active(pipe);
        std::vector<uint8_t> canvas((size_t)W0 * H0 * 4), rotated, img;
        std::vector<float> mix((size_t)frameSize * kChannels);

        const int64_t tickNum = (int64_t)kSampleRate * job.fpsDen;
        const int64_t nFrames = std::max<int64_t>(1, av_rescale_rnd(total, job.fpsNum, tickNum, AV_ROUND_UP));
        int64_t audioPos = 0;

        auto encodeAudioUntil = [&](int64_t until) -> bool {
            while (audioPos < until) {
                const int n = (int)std::min<int64_t>(frameSize, total - audioPos);
                if (n <= 0) break;
                mixAudio(job.audio, job.sources, job.gain, audioPos, n, mix.data());
                if (av_frame_make_writable(af) < 0) return fail("Memória insuficiente.");
                af->nb_samples = n;
                if (mp4) {
                    float* L = reinterpret_cast<float*>(af->data[0]);
                    float* R = reinterpret_cast<float*>(af->data[1]);
                    for (int k = 0; k < n; ++k) {
                        L[k] = std::clamp(mix[k * 2], -1.f, 1.f);
                        R[k] = std::clamp(mix[k * 2 + 1], -1.f, 1.f);
                    }
                } else {
                    int32_t* d = reinterpret_cast<int32_t*>(af->data[0]);
                    for (int k = 0; k < n * 2; ++k)
                        d[k] = (int32_t)std::lround(std::clamp(mix[k], -1.f, 1.f) * 8388607.0) * 256;  // 24 bits
                }
                af->pts = audioPos;
                if (avcodec_send_frame(a.ctx, af) < 0 || !drain(oc, a, pkt, err)) return err.empty() ? fail("Falha no áudio.") : false;
                audioPos += n;
            }
            return true;
        };

        for (int64_t i = 0; i < nFrames; ++i) {
            if (cancel && cancel->load()) return fail("Exportação cancelada.");
            const int64_t t = av_rescale(i, tickNum, job.fpsNum);
            std::memset(canvas.data(), 0, canvas.size());
            const int ci = TL::at(job.video, t);
            if (ci >= 0) {
                const Clip& c = job.video.clips[ci];
                if (c.src >= 0 && c.src < (int)job.sources.size() && job.sources[c.src] && job.sources[c.src]->hasVideo) {
                    auto& d = decs[c.src];
                    if (!d) {
                        d = std::make_unique<VideoDecoder>();
                        std::string derr;
                        if (!d->open(job.sources[c.src]->path, derr)) return fail(job.sources[c.src]->name + ": " + derr);
                    }
                    int w = 0, h = 0;
                    if (d->seekTo(c.in + (t - c.start)) && d->toRGBA(W0, H0, img, w, h, true)) {
                        if (!neutral) Img::process(img.data(), (size_t)w * h, pipe);
                        w = std::min(w, W0);
                        h = std::min(h, H0);
                        const int x0 = (W0 - w) / 2, y0 = (H0 - h) / 2;
                        for (int y = 0; y < h; ++y)
                            std::memcpy(&canvas[((size_t)(y0 + y) * W0 + x0) * 4], &img[(size_t)y * w * 4], (size_t)w * 4);
                    }
                }
            }
            const uint8_t* src = canvas.data();
            int sw = W0;
            if (job.rotation) {
                int rh;
                Img::rotate(canvas.data(), W0, H0, job.rotation, rotated, sw, rh);
                src = rotated.data();
            }
            if (av_frame_make_writable(vf) < 0) return fail("Memória insuficiente.");
            const uint8_t* sp[4] = {src, nullptr, nullptr, nullptr};
            const int sl[4] = {sw * 4, 0, 0, 0};
            sws_scale(sws, sp, sl, 0, H, vf->data, vf->linesize);
            vf->pts = i;
            if (avcodec_send_frame(v.ctx, vf) < 0) return fail("Falha ao codificar o vídeo.");
            if (!drain(oc, v, pkt, err)) return false;
            if (!encodeAudioUntil(std::min(total, av_rescale(i + 1, tickNum, job.fpsNum)))) return false;
            if (progress) progress->store((float)(i + 1) / (float)nFrames);
        }
        if (!encodeAudioUntil(total)) return false;

        // esvazia os codificadores e fecha o arquivo
        avcodec_send_frame(v.ctx, nullptr);
        if (!drain(oc, v, pkt, err)) return false;
        avcodec_send_frame(a.ctx, nullptr);
        if (!drain(oc, a, pkt, err)) return false;
        r = av_write_trailer(oc);
        if (r < 0) return fail("Falha ao finalizar o arquivo (" + Media::avError(r) + ").");
        return true;
    };

    ok = body();
    if (sws) sws_freeContext(sws);
    av_frame_free(&vf);
    av_frame_free(&af);
    av_packet_free(&pkt);
    avcodec_free_context(&v.ctx);
    avcodec_free_context(&a.ctx);
    if (oc) {
        if (oc->pb && !(oc->oformat->flags & AVFMT_NOFILE)) avio_closep(&oc->pb);
        avformat_free_context(oc);
    }
    if (!ok) {
        std::error_code ec;
        std::filesystem::remove(std::filesystem::path(job.path), ec);  // não deixa arquivo pela metade
    }
    return ok;
}
