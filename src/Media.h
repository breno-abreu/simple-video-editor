// Media.h - leitura de mídias com FFmpeg: importação (áudio + miniaturas) e decodificador de vídeo quadro a quadro.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Timeline.h"

struct AVFormatContext;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

// Mínimos/máximos por bloco do áudio de uma mídia, para desenhar a forma de onda depressa.
struct PeakCache {
    static constexpr int64_t kBlock = 256;
    std::vector<float> mn, mx;
    void build(const std::vector<float>& pcm);
    // mínimo/máximo (dos dois canais) dos frames [a, b)
    void range(const std::vector<float>& pcm, int64_t a, int64_t b, float& lo, float& hi) const;
};

// Uma mídia importada. Depois de pronta, não muda mais (pode ser lida por várias threads).
struct Source {
    std::wstring path;
    std::string name;           // nome do arquivo (UTF-8)
    bool hasVideo = false, hasAudio = false;
    int width = 0, height = 0;  // tamanho como deve ser exibido (já girado pela orientação gravada no arquivo)
    int srcRot = 0;             // rotação gravada no arquivo (graus, sentido horário)
    int fpsNum = 30, fpsDen = 1;
    int64_t duration = 0;       // ticks (1/48000 s)
    std::string videoCodec, audioCodec;

    std::vector<float> pcm;     // áudio a 48 kHz estéreo, começando no instante 0 da mídia
    PeakCache peaks;
    int64_t pcmFrames() const { return (int64_t)pcm.size() / kChannels; }

    // miniaturas para a faixa de vídeo: um atlas RGBA com 'thumbCols' colunas
    int thumbW = 0, thumbH = 0, thumbCols = 0, atlasW = 0, atlasH = 0;
    std::vector<int64_t> thumbTimes;
    std::vector<uint8_t> atlas;
};

namespace Media {

// Extensões aceitas na importação (sem ponto). Usadas no filtro da janela "abrir" e no arrastar-e-soltar.
const std::vector<std::wstring>& videoExtensions();
const std::vector<std::wstring>& audioExtensions();
bool isSupportedFile(const std::wstring& path);

// Lê a mídia inteira: informações, áudio (convertido para 48 kHz estéreo) e miniaturas.
bool import(const std::wstring& path, Source& out, std::atomic<float>* progress, const std::atomic<bool>* cancel,
            std::string& err);

std::string toUtf8(const std::wstring& w);
std::wstring fromUtf8(const std::string& s);
std::string avError(int code);

}  // namespace Media

// Decodificador de vídeo com busca por tempo. Mantém um quadro adiantado para a reprodução ficar fluida.
class VideoDecoder {
public:
    VideoDecoder() = default;
    ~VideoDecoder() { close(); }
    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;

    bool open(const std::wstring& path, std::string& err);
    void close();
    bool isOpen() const { return codec_ != nullptr; }
    void setFast(bool fast);  // pula quadros não usados como referência (só para miniaturas)

    // Posiciona no quadro que aparece no instante t (ticks, tempo da mídia). false = sem quadro.
    bool seekTo(int64_t t);
    int64_t currentTime() const { return curT_; }  // instante do quadro atual (ticks)
    uint64_t currentSerial() const { return serial_; }  // muda a cada quadro novo

    // Converte o quadro atual para RGBA, já girado pela orientação do arquivo, cabendo em maxW x maxH
    // (0 = tamanho original; upscale = também aumenta até caber). 'w'/'h' recebem o tamanho final.
    bool toRGBA(int maxW, int maxH, std::vector<uint8_t>& out, int& w, int& h, bool upscale = false);

    int srcRot() const { return srcRot_; }
    int displayW() const { return dispW_; }
    int displayH() const { return dispH_; }

private:
    bool decodeNext(AVFrame* into, int64_t& t);  // próximo quadro na ordem; false = fim
    void doSeek(int64_t t);

    AVFormatContext* fmt_ = nullptr;
    AVCodecContext* codec_ = nullptr;
    AVPacket* pkt_ = nullptr;
    AVFrame *cur_ = nullptr, *next_ = nullptr, *tmp_ = nullptr;
    SwsContext* sws_ = nullptr;
    std::vector<uint8_t> rotBuf_, scaleBuf_;
    int stream_ = -1;
    int64_t originTicks_ = 0;  // início do arquivo (ticks), vira o instante 0
    int64_t curT_ = INT64_MIN, nextT_ = INT64_MIN;
    bool hasCur_ = false, hasNext_ = false, eof_ = false;
    bool firstAfterSeek_ = false;  // o quadro atual é o primeiro depois de uma busca
    int64_t seekFloor_ = 0;        // alvo da última busca
    uint64_t serial_ = 0;
    int srcRot_ = 0, dispW_ = 0, dispH_ = 0;
};
