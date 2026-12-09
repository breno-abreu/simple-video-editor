#include "Media.h"

#include <windows.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "Image.h"

namespace fs = std::filesystem;

static const AVRational kTickTB = {1, kSampleRate};
static constexpr int64_t kSec = kSampleRate;

// ============================================================================
// Utilitários
// ============================================================================
namespace Media {

std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring fromUtf8(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string avError(int code) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buf, sizeof buf);
    return buf;
}

const std::vector<std::wstring>& videoExtensions() {
    static const std::vector<std::wstring> v = {
        L"mp4", L"m4v", L"mov", L"qt",  L"mkv",  L"webm", L"avi", L"wmv",  L"asf", L"flv", L"f4v", L"mpg",
        L"mpeg", L"mpe", L"m1v", L"m2v", L"mp2v", L"vob", L"ts",  L"mts",  L"m2ts", L"m2t", L"tod", L"3gp",
        L"3g2",  L"mxf", L"ogv", L"dv",  L"divx", L"xvid", L"rm", L"rmvb", L"y4m", L"nut", L"h264", L"264",
        L"h265", L"265", L"hevc", L"ivf", L"obu", L"gif",  L"swf", L"amv", L"mjpeg", L"mjpg", L"wtv", L"dvr-ms"};
    return v;
}

const std::vector<std::wstring>& audioExtensions() {
    static const std::vector<std::wstring> v = {L"wav", L"mp3", L"m4a", L"aac", L"flac", L"ogg", L"oga", L"opus",
                                                L"wma", L"aiff", L"aif", L"aifc", L"ac3", L"eac3", L"dts", L"mka",
                                                L"caf", L"amr", L"au", L"snd", L"w64", L"wv", L"ape", L"mpc", L"tta"};
    return v;
}

bool isSupportedFile(const std::wstring& path) {
    std::wstring ext = fs::path(path).extension().wstring();
    if (ext.size() < 2) return false;
    ext = ext.substr(1);
    for (auto& c : ext) c = (wchar_t)towlower(c);
    for (auto& e : videoExtensions())
        if (e == ext) return true;
    for (auto& e : audioExtensions())
        if (e == ext) return true;
    return false;
}

}  // namespace Media

// ============================================================================
// Cache de picos
// ============================================================================
void PeakCache::build(const std::vector<float>& pcm) {
    const int64_t frames = (int64_t)pcm.size() / kChannels;
    const size_t nb = (size_t)((frames + kBlock - 1) / kBlock);
    mn.assign(nb, 0.f);
    mx.assign(nb, 0.f);
    for (size_t b = 0; b < nb; ++b) {
        int64_t f0 = (int64_t)b * kBlock, f1 = std::min(f0 + kBlock, frames);
        float lo = 0.f, hi = 0.f;
        const float* p = pcm.data() + f0 * kChannels;
        for (int64_t i = 0; i < (f1 - f0) * kChannels; ++i) {
            lo = std::min(lo, p[i]);
            hi = std::max(hi, p[i]);
        }
        mn[b] = lo;
        mx[b] = hi;
    }
}

void PeakCache::range(const std::vector<float>& pcm, int64_t a, int64_t b, float& lo, float& hi) const {
    const int64_t frames = (int64_t)pcm.size() / kChannels;
    a = std::clamp<int64_t>(a, 0, frames);
    b = std::clamp<int64_t>(b, 0, frames);
    lo = hi = 0.f;
    if (b <= a) return;
    if (b - a >= kBlock * 2) {
        int64_t b0 = a / kBlock, b1 = std::min<int64_t>((b - 1) / kBlock, (int64_t)mn.size() - 1);
        for (int64_t k = b0; k <= b1; ++k) {
            lo = std::min(lo, mn[(size_t)k]);
            hi = std::max(hi, mx[(size_t)k]);
        }
    } else {
        const float* p = pcm.data() + a * kChannels;
        for (int64_t i = 0; i < (b - a) * kChannels; ++i) {
            lo = std::min(lo, p[i]);
            hi = std::max(hi, p[i]);
        }
    }
}

// ============================================================================
// Abertura de arquivo
// ============================================================================
namespace {

bool openFormat(const std::wstring& path, AVFormatContext*& fmt, std::string& err) {
    fmt = nullptr;
    int r = avformat_open_input(&fmt, Media::toUtf8(path).c_str(), nullptr, nullptr);
    if (r < 0) {
        err = "Não foi possível abrir o arquivo (" + Media::avError(r) + ").";
        return false;
    }
    r = avformat_find_stream_info(fmt, nullptr);
    if (r < 0) {
        avformat_close_input(&fmt);
        err = "Formato de arquivo não reconhecido.";
        return false;
    }
    return true;
}

// Melhor fluxo de vídeo "de verdade" (ignora capas de álbum embutidas).
int findVideoStream(AVFormatContext* fmt) {
    int best = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (best >= 0 && (fmt->streams[best]->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
        best = -1;
        for (unsigned i = 0; i < fmt->nb_streams; ++i) {
            AVStream* st = fmt->streams[i];
            if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !(st->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
                best = (int)i;
                break;
            }
        }
    }
    return best;
}

int64_t originTicks(AVFormatContext* fmt) {
    return fmt->start_time != AV_NOPTS_VALUE ? av_rescale_q(fmt->start_time, AV_TIME_BASE_Q, kTickTB) : 0;
}

// Rotação gravada no arquivo (celulares gravam "em pé" assim), em graus no sentido horário.
int streamRotation(AVStream* st) {
    const AVPacketSideData* sd =
        av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (!sd || sd->size < 9 * 4) return 0;
    double ccw = av_display_rotation_get(reinterpret_cast<const int32_t*>(sd->data));
    if (std::isnan(ccw)) return 0;
    int cw = (int)std::lround(-ccw / 90.0) * 90;
    return ((cw % 360) + 360) % 360;
}

AVCodecContext* openCodec(AVStream* st, std::string& err) {
    const AVCodec* dec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!dec) {
        err = std::string("Codec não suportado: ") + avcodec_get_name(st->codecpar->codec_id) + ".";
        return nullptr;
    }
    AVCodecContext* c = avcodec_alloc_context3(dec);
    avcodec_parameters_to_context(c, st->codecpar);
    c->pkt_timebase = st->time_base;
    c->thread_count = 0;  // automático: usa todos os núcleos
    c->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    int r = avcodec_open2(c, dec, nullptr);
    if (r < 0) {
        avcodec_free_context(&c);
        err = "Falha ao abrir o decodificador (" + Media::avError(r) + ").";
        return nullptr;
    }
    return c;
}

// Decodifica todo o áudio do arquivo para 48 kHz estéreo float.
bool decodeAudio(AVFormatContext* fmt, int si, int64_t origin, int64_t durTicks, std::vector<float>& pcm,
                 std::atomic<float>* progress, float p0, float p1, const std::atomic<bool>* cancel, std::string& err) {
    AVStream* st = fmt->streams[si];
    AVCodecContext* c = openCodec(st, err);
    if (!c) return false;
    SwrContext* swr = nullptr;
    AVChannelLayout outLayout = AV_CHANNEL_LAYOUT_STEREO;
    AVChannelLayout inLayout = {};  // zerado: o copy/uninit do FFmpeg libera o conteúdo anterior
    if (c->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC || c->ch_layout.nb_channels <= 0)
        av_channel_layout_default(&inLayout, std::max(1, c->ch_layout.nb_channels));
    else
        av_channel_layout_copy(&inLayout, &c->ch_layout);
    if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_FLT, kSampleRate, &inLayout, c->sample_fmt, c->sample_rate, 0,
                            nullptr) < 0 ||
        swr_init(swr) < 0) {
        av_channel_layout_uninit(&inLayout);
        swr_free(&swr);
        avcodec_free_context(&c);
        err = "Não foi possível converter o áudio.";
        return false;
    }
    av_channel_layout_uninit(&inLayout);

    AVPacket* pkt = av_packet_alloc();
    AVFrame* fr = av_frame_alloc();
    std::vector<float> buf;
    int64_t firstT = INT64_MIN;
    bool ok = true;
    if (durTicks > 0) pcm.reserve((size_t)(durTicks + kSec) * kChannels);

    auto convert = [&](AVFrame* f) {
        int maxOut = swr_get_out_samples(swr, f ? f->nb_samples : 0);
        if (maxOut <= 0) return;
        buf.resize((size_t)maxOut * kChannels);
        uint8_t* outp[1] = {reinterpret_cast<uint8_t*>(buf.data())};
        int n = swr_convert(swr, outp, maxOut, f ? (const uint8_t**)f->extended_data : nullptr, f ? f->nb_samples : 0);
        if (n > 0) pcm.insert(pcm.end(), buf.begin(), buf.begin() + (size_t)n * kChannels);
    };
    auto receive = [&]() {
        while (avcodec_receive_frame(c, fr) == 0) {
            if (firstT == INT64_MIN) {
                int64_t ts = fr->best_effort_timestamp;
                firstT = ts != AV_NOPTS_VALUE ? av_rescale_q(ts, st->time_base, kTickTB) - origin : 0;
                if (firstT > 0) pcm.assign((size_t)firstT * kChannels, 0.f);  // começa depois do vídeo: silêncio antes
            }
            convert(fr);
            if (progress && durTicks > 0)
                progress->store(p0 + (p1 - p0) * std::min(1.f, (float)((double)pcm.size() / kChannels / durTicks)));
            av_frame_unref(fr);
        }
    };
    while (av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == si && avcodec_send_packet(c, pkt) >= 0) receive();
        av_packet_unref(pkt);
        if (cancel && cancel->load()) {
            ok = false;
            err = "Importação cancelada.";
            break;
        }
    }
    if (ok) {
        avcodec_send_packet(c, nullptr);
        receive();
        convert(nullptr);
        if (firstT < 0 && firstT != INT64_MIN) {  // começa antes do vídeo: corta o excesso
            size_t cut = std::min(pcm.size(), (size_t)(-firstT) * kChannels);
            pcm.erase(pcm.begin(), pcm.begin() + cut);
        }
    }
    av_frame_free(&fr);
    av_packet_free(&pkt);
    swr_free(&swr);
    avcodec_free_context(&c);
    return ok;
}

}  // namespace

// ============================================================================
// Importação
// ============================================================================
bool Media::import(const std::wstring& path, Source& out, std::atomic<float>* progress, const std::atomic<bool>* cancel,
                   std::string& err) {
    out = Source{};
    out.path = path;
    out.name = toUtf8(fs::path(path).filename().wstring());
    AVFormatContext* fmt = nullptr;
    if (!openFormat(path, fmt, err)) return false;

    const int vi = findVideoStream(fmt);
    const int ai = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    const int64_t origin = originTicks(fmt);
    int64_t dur = fmt->duration != AV_NOPTS_VALUE ? av_rescale_q(fmt->duration, AV_TIME_BASE_Q, kTickTB) : 0;

    if (vi >= 0) {
        AVStream* st = fmt->streams[vi];
        out.hasVideo = true;
        out.videoCodec = avcodec_get_name(st->codecpar->codec_id);
        out.srcRot = streamRotation(st);
        const bool swap = out.srcRot == 90 || out.srcRot == 270;
        out.width = swap ? st->codecpar->height : st->codecpar->width;
        out.height = swap ? st->codecpar->width : st->codecpar->height;
        AVRational fr = av_guess_frame_rate(fmt, st, nullptr);
        if (fr.num <= 0 || fr.den <= 0 || av_q2d(fr) > 240.0 || av_q2d(fr) < 1.0) fr = {30, 1};
        out.fpsNum = fr.num;
        out.fpsDen = fr.den;
        if (dur <= 0 && st->duration != AV_NOPTS_VALUE) dur = av_rescale_q(st->duration, st->time_base, kTickTB);
        if (out.width <= 0 || out.height <= 0) out.hasVideo = false;
    }
    if (ai >= 0) {
        out.hasAudio = true;
        out.audioCodec = avcodec_get_name(fmt->streams[ai]->codecpar->codec_id);
    }
    if (!out.hasVideo && !out.hasAudio) {
        avformat_close_input(&fmt);
        err = "O arquivo não tem vídeo nem áudio que o app consiga ler.";
        return false;
    }

    const float audioShare = out.hasVideo ? 0.6f : 1.f;
    if (out.hasAudio) {
        if (!decodeAudio(fmt, ai, origin, dur, out.pcm, progress, 0.f, audioShare, cancel, err)) {
            avformat_close_input(&fmt);
            return false;
        }
        out.peaks.build(out.pcm);
        dur = std::max(dur, out.pcmFrames());
    }
    avformat_close_input(&fmt);
    out.duration = dur;
    if (out.duration <= 0) {
        err = "Não foi possível descobrir a duração do arquivo.";
        return false;
    }

    // miniaturas: uma a cada ~1 s (no máximo 150), lidas com um decodificador rápido
    if (out.hasVideo) {
        VideoDecoder d;
        std::string derr;
        if (!d.open(path, derr)) {
            err = derr;
            return false;
        }
        d.setFast(true);
        const double secs = (double)out.duration / kSec;
        const int n = std::clamp((int)std::ceil(secs), 1, 150);
        out.thumbH = 90;
        out.thumbW = std::clamp((int)std::lround(90.0 * out.width / out.height), 30, 220);
        out.thumbCols = 16;
        out.atlasW = out.thumbW * std::min(n, out.thumbCols);
        out.atlasH = out.thumbH * ((n + out.thumbCols - 1) / out.thumbCols);
        out.atlas.assign((size_t)out.atlasW * out.atlasH * 4, 0);
        for (size_t i = 3; i < out.atlas.size(); i += 4) out.atlas[i] = 255;
        std::vector<uint8_t> img;
        for (int i = 0; i < n; ++i) {
            if (cancel && cancel->load()) {
                err = "Importação cancelada.";
                return false;
            }
            const int64_t t = (int64_t)((i + 0.5) * out.duration / n);
            out.thumbTimes.push_back(t);
            int w = 0, h = 0;
            if (d.seekTo(t) && d.toRGBA(out.thumbW, out.thumbH, img, w, h)) {
                const int cx = (i % out.thumbCols) * out.thumbW + (out.thumbW - w) / 2;
                const int cy = (i / out.thumbCols) * out.thumbH + (out.thumbH - h) / 2;
                for (int y = 0; y < h && cy + y < out.atlasH; ++y)
                    std::memcpy(&out.atlas[((size_t)(cy + y) * out.atlasW + cx) * 4], &img[(size_t)y * w * 4],
                                (size_t)std::min(w, out.atlasW - cx) * 4);
            }
            if (progress) progress->store(audioShare + (1.f - audioShare) * (i + 1) / n);
        }
    }
    if (progress) progress->store(1.f);
    return true;
}

// ============================================================================
// Decodificador de vídeo
// ============================================================================
bool VideoDecoder::open(const std::wstring& path, std::string& err) {
    close();
    if (!openFormat(path, fmt_, err)) return false;
    stream_ = findVideoStream(fmt_);
    if (stream_ < 0) {
        err = "O arquivo não tem vídeo.";
        close();
        return false;
    }
    // descarta os pacotes dos outros fluxos já na leitura
    for (unsigned i = 0; i < fmt_->nb_streams; ++i)
        if ((int)i != stream_) fmt_->streams[i]->discard = AVDISCARD_ALL;
    AVStream* st = fmt_->streams[stream_];
    codec_ = openCodec(st, err);
    if (!codec_) {
        close();
        return false;
    }
    originTicks_ = originTicks(fmt_);
    srcRot_ = streamRotation(st);
    const bool swap = srcRot_ == 90 || srcRot_ == 270;
    dispW_ = swap ? st->codecpar->height : st->codecpar->width;
    dispH_ = swap ? st->codecpar->width : st->codecpar->height;
    pkt_ = av_packet_alloc();
    cur_ = av_frame_alloc();
    next_ = av_frame_alloc();
    tmp_ = av_frame_alloc();
    hasCur_ = hasNext_ = eof_ = false;
    return true;
}

void VideoDecoder::close() {
    if (sws_) sws_freeContext(sws_);
    sws_ = nullptr;
    av_frame_free(&cur_);
    av_frame_free(&next_);
    av_frame_free(&tmp_);
    av_packet_free(&pkt_);
    avcodec_free_context(&codec_);
    if (fmt_) avformat_close_input(&fmt_);
    fmt_ = nullptr;
    stream_ = -1;
    hasCur_ = hasNext_ = false;
}

void VideoDecoder::setFast(bool fast) {
    if (codec_) codec_->skip_frame = fast ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
}

bool VideoDecoder::decodeNext(AVFrame* into, int64_t& t) {
    AVStream* st = fmt_->streams[stream_];
    for (;;) {
        int r = avcodec_receive_frame(codec_, into);
        if (r == 0) {
            int64_t ts = into->best_effort_timestamp;
            if (ts == AV_NOPTS_VALUE) ts = into->pts;
            if (ts != AV_NOPTS_VALUE) {
                t = av_rescale_q(ts, st->time_base, kTickTB) - originTicks_;
            } else {  // sem carimbo de tempo: estima pelo quadro anterior
                AVRational fr = av_guess_frame_rate(fmt_, st, nullptr);
                t = (hasCur_ ? curT_ : 0) + (fr.num > 0 ? av_rescale_q(1, av_inv_q(fr), kTickTB) : kSec / 30);
            }
            return true;
        }
        if (r != AVERROR(EAGAIN) || eof_) return false;
        for (;;) {
            r = av_read_frame(fmt_, pkt_);
            if (r < 0) {
                eof_ = true;
                avcodec_send_packet(codec_, nullptr);
                break;
            }
            if (pkt_->stream_index == stream_) {
                avcodec_send_packet(codec_, pkt_);
                av_packet_unref(pkt_);
                break;
            }
            av_packet_unref(pkt_);
        }
    }
}

void VideoDecoder::doSeek(int64_t t) {
    AVStream* st = fmt_->streams[stream_];
    int64_t back = 0;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const int64_t target = std::max<int64_t>(0, t - back);
        const int64_t ts = av_rescale_q(target + originTicks_, kTickTB, st->time_base);
        if (av_seek_frame(fmt_, stream_, ts, AVSEEK_FLAG_BACKWARD) < 0) av_seek_frame(fmt_, -1, 0, AVSEEK_FLAG_BYTE);
        avcodec_flush_buffers(codec_);
        eof_ = false;
        hasNext_ = false;
        hasCur_ = decodeNext(cur_, curT_);
        if (!hasCur_ || curT_ <= t || target == 0) break;
        back += kSec * 2 * (attempt + 1);  // caiu depois do alvo: tenta de mais longe
    }
    if (hasCur_) hasNext_ = decodeNext(next_, nextT_);
    firstAfterSeek_ = true;
    seekFloor_ = t;
    ++serial_;
}

bool VideoDecoder::seekTo(int64_t t) {
    if (!codec_) return false;
    const bool behind = hasCur_ && t < curT_ && !(firstAfterSeek_ && t >= seekFloor_);
    if (!hasCur_ || behind || t > curT_ + kSec * 2) doSeek(t);
    while (hasCur_ && hasNext_ && nextT_ <= t) {
        std::swap(cur_, next_);
        curT_ = nextT_;
        av_frame_unref(next_);
        hasNext_ = decodeNext(next_, nextT_);
        firstAfterSeek_ = false;
        ++serial_;
    }
    return hasCur_;
}

bool VideoDecoder::toRGBA(int maxW, int maxH, std::vector<uint8_t>& out, int& w, int& h, bool upscale) {
    if (!hasCur_) return false;
    const AVFrame* f = cur_;
    const int sw = f->width, sh = f->height;
    if (sw <= 0 || sh <= 0) return false;
    const bool swap = srcRot_ == 90 || srcRot_ == 270;
    const int dw = swap ? sh : sw, dh = swap ? sw : sh;
    double sc = 1.0;
    if (maxW > 0 && maxH > 0) {
        sc = std::min((double)maxW / dw, (double)maxH / dh);
        if (!upscale) sc = std::min(1.0, sc);
    }
    const int tw = std::max(2, (int)std::lround(sw * sc)), th = std::max(2, (int)std::lround(sh * sc));

    sws_ = sws_getCachedContext(sws_, sw, sh, (AVPixelFormat)f->format, tw, th, AV_PIX_FMT_RGBA,
                                sc < 0.999 && !upscale ? SWS_BILINEAR : SWS_BICUBIC, nullptr, nullptr, nullptr);
    if (!sws_) return false;
    // matriz de cor certa (BT.709 em HD, BT.601 em SD) e faixa de níveis (TV x PC)
    int cs = SWS_CS_DEFAULT;
    switch (f->colorspace) {
        case AVCOL_SPC_BT709: cs = SWS_CS_ITU709; break;
        case AVCOL_SPC_BT470BG:
        case AVCOL_SPC_SMPTE170M: cs = SWS_CS_ITU601; break;
        case AVCOL_SPC_BT2020_NCL:
        case AVCOL_SPC_BT2020_CL: cs = SWS_CS_BT2020; break;
        default: cs = sh >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601; break;
    }
    const AVPixelFormat pf = (AVPixelFormat)f->format;
    const int fullRange = f->color_range == AVCOL_RANGE_JPEG || pf == AV_PIX_FMT_YUVJ420P || pf == AV_PIX_FMT_YUVJ422P ||
                          pf == AV_PIX_FMT_YUVJ444P;
    const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(pf);
    if (d && !(d->flags & AV_PIX_FMT_FLAG_RGB))
        sws_setColorspaceDetails(sws_, sws_getCoefficients(cs), fullRange, sws_getCoefficients(SWS_CS_DEFAULT), 1, 0,
                                 1 << 16, 1 << 16);

    // o swscale escreve em blocos (SIMD): precisa de linhas alinhadas e folga no fim, senão passa do buffer
    const int stride = (tw * 4 + 63) & ~63;
    scaleBuf_.resize((size_t)stride * th + 256);
    uint8_t* dp[4] = {scaleBuf_.data(), nullptr, nullptr, nullptr};
    int dl[4] = {stride, 0, 0, 0};
    sws_scale(sws_, f->data, f->linesize, 0, sh, dp, dl);
    std::vector<uint8_t>& dst = srcRot_ ? rotBuf_ : out;
    dst.resize((size_t)tw * th * 4);
    for (int y = 0; y < th; ++y) std::memcpy(&dst[(size_t)y * tw * 4], &scaleBuf_[(size_t)y * stride], (size_t)tw * 4);
    if (srcRot_) {
        Img::rotate(rotBuf_.data(), tw, th, srcRot_, out, w, h);
    } else {
        w = tw;
        h = th;
    }
    return true;
}
