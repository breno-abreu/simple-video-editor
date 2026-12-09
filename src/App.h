// App.h - estado da aplicação e interface (Dear ImGui).
#pragma once
#include <windows.h>
#include <d3d11.h>

#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "AudioEngine.h"
#include "Export.h"
#include "Image.h"
#include "Media.h"
#include "Preview.h"
#include "Project.h"
#include "Timeline.h"
#include "imgui.h"

struct MeterState {
    float level = -120.f;  // nível exibido (dB), com queda suave
    float hold = -120.f;   // marcador de pico
    float holdTime = 0.f;
    float maxDb = -120.f;  // maior pico desde o último reset
    bool clip = false;     // trava até clicar no LED
    void update(float peakLinear, float dt, float clipThreshold);
    void reset() {
        maxDb = -120.f;
        clip = false;
        hold = level;
    }
};

// Textura do Direct3D para mostrar imagens RGBA na interface.
struct Texture {
    ID3D11Texture2D* tex = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    int w = 0, h = 0;
    bool dynamic = false;
    void release();
    ImTextureID id() const { return (ImTextureID)(uintptr_t)srv; }
};

class App {
public:
    bool init(HWND hwnd, float dpiScale, ID3D11Device* dev, ID3D11DeviceContext* ctx);
    void shutdown();
    void tick();   // serviço de importação/exportação; chamado sempre, mesmo minimizado
    void frame();  // desenha a interface
    bool requestClose();
    bool shouldClose() const { return closeNow_; }
    std::wstring windowTitle() const;
    ImVec4 clearColor() const;
    void dropFiles(const std::vector<std::wstring>& files);

private:
    enum LaneId { kVideo = 1, kAudio = 2 };

    // ---------- ações ----------
    void togglePlay();
    void seek(int64_t t);
    void stepFrames(int n);
    void splitAtPlayhead();
    void deleteSelection(bool ripple);
    void copySelection(bool cut);
    void paste();
    void selectAll();
    void undo();
    void redo();
    void importMedia();
    void queueImport(const std::vector<std::wstring>& files);
    void startNextImport();
    void finishImport();
    void placeSource(int idx);
    void newProject();
    void openProject();
    bool saveProject(bool saveAs);
    void exportVideo();
    void startExport();
    enum class PendingAction { None, New, Open, Close };
    void requestAction(PendingAction a);
    void runAction(PendingAction a);
    void doNewProject();
    void doOpenProject();
    void clearProject();
    void refreshDevices();
    void selectOutput(int index);
    void setGainDb(float db);
    void rotate(int delta);
    void zoomAt(float x, double factor);
    void zoomFit();
    void toast(const std::string& msg, bool error = false);
    void timelineChanged();  // avisa o motor de áudio e a pré-visualização
    int64_t contentEnd() const { return std::max(video_.end(), audio_.end()); }
    int64_t frameTicks() const { return (int64_t)kSampleRate * fpsDen_ / std::max(1, fpsNum_); }
    bool busy() const { return exporting_ || importing_; }

    struct Snapshot {
        Lane video, audio;
    };
    void pushUndo();
    void applySnapshot(Snapshot&& s);

    // ---------- interface ----------
    bool loadFonts();
    void setupStyle();
    void applyColors();
    void loadSettings();
    void saveSettings();
    void updateMeters(float dt);
    void handleShortcuts();
    void updatePreviewTexture();
    void drawToolbar(ImVec2 a, ImVec2 b);
    void drawSidePanel(ImVec2 a, ImVec2 b);
    void drawVideoControls(ImVec2 a, float w, float& y);
    void drawMixer(ImVec2 a, ImVec2 b);
    void drawPreview(ImVec2 a, ImVec2 b);
    void drawTimeline(ImVec2 a, ImVec2 b);
    void drawVideoClip(ImDrawList* dl, const Clip& c, ImVec2 a, ImVec2 b, bool ghost);
    void drawAudioClip(ImDrawList* dl, const Clip& c, ImVec2 a, ImVec2 b, bool ghost);
    void drawStatusBar(ImVec2 a, ImVec2 b);
    void drawOverlays();
    void drawExportDialog();
    void drawConfirmDialog();
    void drawNameDialog();
    bool beginModal(const char* id, float width);
    void endModal();
    void modalTitle(const char* title);
    bool modalButton(const char* label, float width, int style);
    void modalText(const char* s, ImU32 color);
    bool choiceCard(const char* id, const char* title, const char* line1, const char* line2, bool selected, ImVec2 size);
    bool iconButton(const char* id, const char* icon, ImVec2 pos, ImVec2 size, const char* tip, int style,
                    bool enabled = true, bool active = false);
    void loadLut();
    void startLutScan(const std::wstring& folder);
    void stopLutScan();
    void updateLutPreviews();
    void drawLutList(float x, float w, float& y, bool enabled);
    bool isSelected(int lane, const Clip& c) const;
    void toggleSync();
    bool adjustSlider(const char* id, const char* label, float& v, float lo, float hi, float step, const char* fmt,
                      float width, ImU32 grad0 = 0, ImU32 grad1 = 0);
    void drawMeter(ImVec2 p, ImVec2 size, const MeterState& m);
    bool clipLed(const char* id, ImVec2 p, ImVec2 size, const MeterState& a, const MeterState& b);
    void drawFader(ImVec2 p, ImVec2 size);
    bool deviceCombo(const char* id, const char* icon, const std::vector<AudioDevice>& devs, int current, float width,
                     int& chosen);
    Texture* thumbTexture(int src);
    bool uploadTexture(Texture& t, const uint8_t* rgba, int w, int h, bool dynamic);

    double tickToX(double t) const { return laneL_ + (t - viewStart_) / tpp_; }
    int64_t xToTick(double x) const;
    float gainLinear() const;
    const Source* source(int idx) const {
        return idx >= 0 && idx < (int)sources_.size() ? sources_[idx].get() : nullptr;
    }

    HWND hwnd_ = nullptr;
    ID3D11Device* dev_ = nullptr;
    ID3D11DeviceContext* ctx_ = nullptr;
    float S = 1.f;          // escala de DPI
    float timelineH_ = 250.f;  // altura da linha do tempo (px sem DPI), salva nas preferências

    AudioEngine eng_;
    VideoPreview preview_;

    // ---------- projeto ----------
    std::vector<std::shared_ptr<Source>> sources_;
    Lane video_, audio_;
    int projW_ = 0, projH_ = 0, fpsNum_ = 30, fpsDen_ = 1;  // tamanho do primeiro vídeo importado
    int rotation_ = 0;                                      // 0, 90, 180, 270 (sentido horário)
    VideoAdjust adjust_;
    std::shared_ptr<const Lut3D> cube_;  // LUT 3D carregada (opcional)
    float gainDb_ = 0.f;
    int outIdx_ = -1;
    std::string outputErr_;

    int64_t playhead_ = 0;
    bool hasSel_ = false;
    int64_t selA_ = 0, selB_ = 0;
    int selLanes_ = kVideo | kAudio;

    struct Clipboard {
        std::vector<Clip> video, audio;
        int64_t len = 0;
        int lanes = 0;
    } clip_;

    double viewStart_ = 0.0;  // tick no canto esquerdo
    double tpp_ = 2000.0;     // ticks por pixel
    float laneL_ = 0.f, laneW_ = 1000.f;
    float vLaneY0_ = 0, vLaneY1_ = 0, aLaneY0_ = 0, aLaneY1_ = 0;

    enum class Drag { None, Select, Move, TrimL, TrimR, Scrub, Scroll, Split };
    Drag drag_ = Drag::None;
    int dragLane_ = 0;          // faixa do clipe sendo movido/aparado
    Clip dragOrig_{};           // clipe sob o mouse quando o arraste começou
    struct LaneClip {
        int lane;
        Clip c;
    };
    std::vector<LaneClip> dragGroup_;  // clipes que se movem juntos (posição original)
    std::vector<LaneClip> selClips_;   // clipes selecionados (clique na barra; Ctrl+clique soma)
    bool syncMode_ = false;            // "mover tudo": vídeo e áudio juntos, podendo passar antes do 0
    int64_t dragDelta_ = 0;
    bool dragStarted_ = false;
    float dragX0_ = 0.f, dragY0_ = 0.f, splitOrig_ = 0.f;
    double scrollOrig_ = 0.0;
    int selStartLane_ = 0;
    std::vector<int64_t> snapPoints_;

    std::vector<Snapshot> undo_, redo_;
    bool dirty_ = false;
    std::wstring path_;

    MeterState outL_, outR_;

    // pré-visualização
    PreviewFrame frame_;
    Texture previewTex_;
    std::vector<uint8_t> adjusted_;
    bool previewDirty_ = true;
    VideoAdjust shownAdjust_;
    std::shared_ptr<const Lut3D> shownCube_;
    float sideScroll_ = 0.f, sideScrollTarget_ = 0.f;  // rolagem suave: posição atual e destino
    bool sideScrollable_ = false;  // painel rolável: a roda rola o painel em vez de mexer nos sliders
    ImVec2 faderA_{}, faderB_{};   // área do fader (a roda continua mudando o volume ali)
    int sideTab_ = 0;         // aba do painel lateral: 0 = vídeo, 1 = áudio  // rolagem do painel lateral (janela baixa)
    std::map<const Source*, Texture> thumbs_;

    std::string toastMsg_;
    float toastT_ = 0.f;
    bool toastErr_ = false;
    float time_ = 0.f;

    ImFont *fUI_ = nullptr, *fBold_ = nullptr, *fSmall_ = nullptr, *fBig_ = nullptr, *fIcon_ = nullptr,
           *fIconLg_ = nullptr, *fIconXL_ = nullptr;

    // importação (uma mídia por vez, numa thread)
    struct ImportItem {
        std::wstring path;
        int slot = -1;  // >= 0: posição já reservada (ao abrir um projeto)
    };
    std::deque<ImportItem> importQueue_;
    ImportItem importing_item_;
    std::thread importThread_;
    std::atomic<bool> importDone_{false}, importCancel_{false};
    std::atomic<float> importProgress_{0.f};
    bool importing_ = false, importOk_ = false;
    std::string importErr_;
    std::shared_ptr<Source> importResult_;
    int importTotal_ = 0, importIndex_ = 0;

    // exportação
    std::thread exportThread_;
    std::atomic<bool> exporting_{false}, exportDone_{false}, exportCancel_{false};
    std::atomic<float> exportProgress_{0.f};
    bool exportOk_ = false;
    std::string exportErr_;
    std::wstring exportPath_;
    int exportFormat_ = kExportMp4;
    bool exportDialogOpen_ = false;

    // galeria de LUTs: todas as .cube de uma pasta, cada uma aplicada no quadro atual
    struct LutItem {
        std::shared_ptr<Lut3D> lut;
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
        Texture tex;
    };
    std::vector<LutItem> lutItems_;  // protegida por lutMx_ enquanto carrega
    std::mutex lutMx_;
    std::thread lutThread_;
    std::atomic<bool> lutCancel_{false};
    std::atomic<int> lutTotal_{0}, lutDone_{0};
    std::vector<uint8_t> lutBase_;   // quadro atual reduzido (já girado) usado nas prévias
    int lutBaseW_ = 0, lutBaseH_ = 0;
    Texture lutBaseTex_;             // prévia "sem LUT"
    std::wstring lutFolder_;
    std::string lutFolderName_;
    std::string lutPreviewKey_;      // estado usado nas miniaturas atuais (refaz quando muda)
    double lutPreviewT_ = -1.0;
    uint64_t frameGen_ = 0;          // conta os quadros novos do preview
    bool lutHoverOn_ = false;        // mouse sobre uma LUT da lista: o preview mostra ela (sem aplicar)
    std::shared_ptr<const Lut3D> lutHover_;

    PendingAction pending_ = PendingAction::None;
    std::string projectName_ = "Sem título";
    char nameBuf_[128] = {};
    std::string nameErr_;
    bool nameOpen_ = false, nameRefocus_ = false;
    bool projectNamed_ = false;
    bool confirmOpen_ = false, closeNow_ = false, closeAfterExport_ = false;
};
