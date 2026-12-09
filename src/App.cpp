#include "App.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "IconsFontAwesome6.h"
#include "imgui_internal.h"  // ShadeVertsLinearColorGradientKeepAlpha (degradê)
#include "resource.h"
#include "version.h"

namespace fs = std::filesystem;

// ============================================================================
// Paleta e utilitários
// ============================================================================
namespace {

namespace C {
// Paleta de cores; preenchida por applyTheme().
inline ImU32 bg, panel, panel2, panel3, hover, border, text, dim, faint, accent, accentHi, wave, rec, green, yellow, orange,
    well, knobTop, knobBot, knobBorder, knobGroove, knobCenter, knobShadow, dangerHover, dangerHeld, ledOff, ledOffText,
    grid, selFill, playhead, errText, accentDeep, teal, tealWave, screen, tempCold, tempWarm, tintGreen, tintMagenta;
constexpr ImU32 white = IM_COL32(255, 255, 255, 255);

// Tema claro (único tema do app) — o mesmo do Simple Recorder.
void applyTheme() {
    // neutros: cinza-ardósia levemente frio; cores de destaque dessaturadas
    bg = IM_COL32(234, 236, 240, 255);     panel = IM_COL32(250, 250, 252, 255);
    panel2 = IM_COL32(243, 244, 247, 255); panel3 = IM_COL32(232, 234, 239, 255);
    hover = IM_COL32(220, 223, 230, 255);  border = IM_COL32(221, 224, 230, 255);
    text = IM_COL32(43, 47, 58, 255);      dim = IM_COL32(110, 116, 131, 255);
    faint = IM_COL32(162, 167, 179, 255);  accent = IM_COL32(78, 104, 200, 255);
    accentHi = IM_COL32(98, 124, 216, 255); accentDeep = IM_COL32(64, 88, 178, 255); wave = IM_COL32(86, 116, 208, 255);
    rec = IM_COL32(203, 88, 90, 255);
    green = IM_COL32(104, 164, 128, 255);  yellow = IM_COL32(214, 178, 92, 255);
    orange = IM_COL32(212, 136, 92, 255);  well = IM_COL32(236, 238, 242, 255);
    knobTop = IM_COL32(255, 255, 255, 255); knobBot = IM_COL32(225, 228, 234, 255);
    knobBorder = IM_COL32(172, 177, 189, 255); knobGroove = IM_COL32(150, 156, 170, 150);
    knobCenter = IM_COL32(60, 66, 80, 220); knobShadow = IM_COL32(30, 36, 56, 50);
    dangerHover = IM_COL32(246, 230, 230, 255); dangerHeld = IM_COL32(239, 214, 215, 255);
    ledOff = IM_COL32(242, 230, 231, 255); ledOffText = IM_COL32(196, 156, 158, 255);
    grid = IM_COL32(40, 50, 80, 13);  selFill = IM_COL32(78, 104, 200, 34);
    playhead = IM_COL32(43, 47, 58, 225); errText = IM_COL32(180, 70, 72, 255);
    teal = IM_COL32(62, 150, 142, 255);   tealWave = IM_COL32(52, 138, 130, 255);
    screen = IM_COL32(22, 24, 30, 255);
    tempCold = IM_COL32(96, 140, 214, 255);  tempWarm = IM_COL32(222, 190, 84, 255);
    tintGreen = IM_COL32(104, 176, 112, 255); tintMagenta = IM_COL32(200, 98, 186, 255);
}
}  // namespace C

ImU32 withAlpha(ImU32 c, float a) {
    return (c & 0x00FFFFFF) | ((ImU32)(std::clamp(a, 0.f, 1.f) * 255.f) << IM_COL32_A_SHIFT);
}

// Sombra suave sob um retângulo arredondado: camadas que se espalham e desbotam.
void softShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float size, float alpha, float dy) {
    const int n = 10;
    const ImU32 col = IM_COL32(24, 30, 52, 255);
    for (int i = n; i >= 1; --i) {
        float e = size * i / n;
        dl->AddRectFilled(ImVec2(a.x - e, a.y - e + dy), ImVec2(b.x + e, b.y + e + dy), withAlpha(col, alpha / n), rounding + e);
    }
}

// Sombra em degradê numa faixa horizontal.
void edgeShadow(ImDrawList* dl, float x0, float x1, float y, float h, float alpha, bool down) {
    const ImU32 c0 = IM_COL32(24, 30, 52, (int)(alpha * 255)), c1 = IM_COL32(24, 30, 52, 0);
    if (down) dl->AddRectFilledMultiColor(ImVec2(x0, y), ImVec2(x1, y + h), c0, c0, c1, c1);
    else dl->AddRectFilledMultiColor(ImVec2(x0, y - h), ImVec2(x1, y), c1, c1, c0, c0);
}

constexpr float kGainMinDb = -90.f;  // abaixo disso = -inf (mudo)
constexpr float kGainMaxDb = 24.f;
constexpr float kTimelineMinH = 170.f, kTimelineDefaultH = 250.f;

float dbToLin(float db) { return db <= kGainMinDb + 0.05f ? 0.f : std::pow(10.f, db / 20.f); }
float linToDb(float l) { return l > 1e-6f ? 20.f * std::log10(l) : -120.f; }

// Curva do fader: posição (0..1) <-> dB, em segmentos lineares (mais curso perto de 0 dB).
const float kFP[] = {0.f, 0.05f, 0.30f, 0.50f, 0.70f, 0.85f, 1.f};
const float kFD[] = {kGainMinDb, -60.f, -24.f, -12.f, 0.f, 12.f, 24.f};
float faderPosToDb(float p) {
    p = std::clamp(p, 0.f, 1.f);
    for (int i = 1; i < 7; ++i)
        if (p <= kFP[i]) return kFD[i - 1] + (p - kFP[i - 1]) / (kFP[i] - kFP[i - 1]) * (kFD[i] - kFD[i - 1]);
    return kGainMaxDb;
}
float faderDbToPos(float db) {
    db = std::clamp(db, kGainMinDb, kGainMaxDb);
    for (int i = 1; i < 7; ++i)
        if (db <= kFD[i]) return kFP[i - 1] + (db - kFD[i - 1]) / (kFD[i] - kFD[i - 1]) * (kFP[i] - kFP[i - 1]);
    return 1.f;
}

std::string fmtTime(int64_t ticks, bool withMs = true) {
    if (ticks < 0) ticks = 0;
    int64_t ms = ticks * 1000 / kSampleRate;
    int h = (int)(ms / 3600000), m = (int)(ms / 60000 % 60), s = (int)(ms / 1000 % 60), r = (int)(ms % 1000);
    char buf[48];
    if (h > 0)
        withMs ? snprintf(buf, sizeof buf, "%d:%02d:%02d.%03d", h, m, s, r) : snprintf(buf, sizeof buf, "%d:%02d:%02d", h, m, s);
    else
        withMs ? snprintf(buf, sizeof buf, "%02d:%02d.%03d", m, s, r) : snprintf(buf, sizeof buf, "%d:%02d", m, s);
    return buf;
}

std::string fmtDb(float db) {
    if (db <= -119.f) return "-\xE2\x88\x9E";  // -∞
    char b[16];
    snprintf(b, sizeof b, "%+.1f", db);
    return b;
}

std::string fmtFps(int num, int den) {
    char b[32];
    double f = (double)num / std::max(1, den);
    if (std::fabs(f - std::round(f)) < 0.005) snprintf(b, sizeof b, "%d fps", (int)std::lround(f));
    else snprintf(b, sizeof b, "%.2f fps", f);
    for (char* p = b; *p; ++p)
        if (*p == '.') *p = ',';
    return b;
}

ImVec2 textSize(ImFont* f, const char* s) { return f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.f, s); }

void text(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s) { dl->AddText(f, f->FontSize, p, c, s); }

void textCentered(ImDrawList* dl, ImFont* f, ImVec2 a, ImVec2 b, ImU32 c, const char* s) {
    ImVec2 ts = textSize(f, s);
    dl->AddText(f, f->FontSize, ImVec2(std::floor((a.x + b.x - ts.x) * 0.5f), std::floor((a.y + b.y - ts.y) * 0.5f)), c, s);
}

// Texto com dígitos de largura fixa (o cronômetro não "treme").
float monoWidth(ImFont* f, const char* s) {
    float dw = textSize(f, "0").x, w = 0.f;
    for (const char* p = s; *p; ++p) {
        char t[2] = {*p, 0};
        w += std::isdigit((unsigned char)*p) ? dw : textSize(f, t).x;
    }
    return w;
}
void monoText(ImDrawList* dl, ImFont* f, ImVec2 pos, ImU32 c, const char* s) {
    float dw = textSize(f, "0").x;
    for (const char* p = s; *p; ++p) {
        char t[2] = {*p, 0};
        float w = textSize(f, t).x;
        if (std::isdigit((unsigned char)*p)) {
            dl->AddText(f, f->FontSize, ImVec2(pos.x + (dw - w) * 0.5f, pos.y), c, t);
            pos.x += dw;
        } else {
            dl->AddText(f, f->FontSize, pos, c, t);
            pos.x += w;
        }
    }
}

std::string lower(std::string s) {
    for (auto& ch : s) ch = (char)std::tolower((unsigned char)ch);
    return s;
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return fs::path(buf).parent_path().wstring();
}

const char* orientationName(int w, int h) {
    if (w <= 0 || h <= 0) return "Sem vídeo";
    if (w == h) return "Quadrado";
    return w > h ? "Paisagem" : "Retrato";
}

}  // namespace

// ============================================================================
// Medidores e texturas
// ============================================================================
void MeterState::update(float peak, float dt, float clipThreshold) {
    float db = linToDb(peak);
    level = db > level ? db : std::max(db, level - 26.f * dt);  // queda de 26 dB/s
    if (db >= hold) {
        hold = db;
        holdTime = 1.5f;
    } else if ((holdTime -= dt) <= 0.f) {
        hold = std::max(level, hold - 30.f * dt);
    }
    maxDb = std::max(maxDb, db);
    if (peak >= clipThreshold) clip = true;
}

void Texture::release() {
    if (srv) srv->Release();
    if (tex) tex->Release();
    srv = nullptr;
    tex = nullptr;
    w = h = 0;
}

bool App::uploadTexture(Texture& t, const uint8_t* rgba, int w, int h, bool dynamic) {
    if (w <= 0 || h <= 0) return false;
    if (!t.tex || t.w != w || t.h != h || t.dynamic != dynamic || !dynamic) {
        t.release();
        D3D11_TEXTURE2D_DESC d{};
        d.Width = (UINT)w;
        d.Height = (UINT)h;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        d.CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
        D3D11_SUBRESOURCE_DATA init{rgba, (UINT)w * 4, 0};
        if (FAILED(dev_->CreateTexture2D(&d, &init, &t.tex))) return false;
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = d.Format;
        sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        sv.Texture2D.MipLevels = 1;
        if (FAILED(dev_->CreateShaderResourceView(t.tex, &sv, &t.srv))) {
            t.release();
            return false;
        }
        t.w = w;
        t.h = h;
        t.dynamic = dynamic;
        return true;
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx_->Map(t.tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    for (int y = 0; y < h; ++y)
        std::memcpy((uint8_t*)m.pData + (size_t)y * m.RowPitch, rgba + (size_t)y * w * 4, (size_t)w * 4);
    ctx_->Unmap(t.tex, 0);
    return true;
}

Texture* App::thumbTexture(int src) {
    const Source* s = source(src);
    if (!s || s->atlas.empty()) return nullptr;
    auto it = thumbs_.find(s);
    if (it != thumbs_.end()) return it->second.srv ? &it->second : nullptr;
    Texture& t = thumbs_[s];
    uploadTexture(t, s->atlas.data(), s->atlasW, s->atlasH, false);
    return t.srv ? &t : nullptr;
}

// ============================================================================
// Inicialização
// ============================================================================
bool App::init(HWND hwnd, float dpiScale, ID3D11Device* dev, ID3D11DeviceContext* ctx) {
    hwnd_ = hwnd;
    dev_ = dev;
    ctx_ = ctx;
    S = dpiScale;
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    loadSettings();
    if (!lutFolder_.empty()) startLutScan(lutFolder_);  // volta com a última pasta de LUTs
    if (!loadFonts()) toast("Não foi possível carregar as fontes embutidas \xE2\x80\x94 usando fonte padrão.", true);
    setupStyle();
    applyColors();

    eng_.setTimeline(&audio_, &sources_);
    std::string err;
    if (eng_.init(err)) {
        const auto& outs = eng_.outputs();
        int pick = -1;
        for (int i = 0; i < (int)outs.size() && pick < 0; ++i)
            if (outs[i].isDefault) pick = i;
        if (pick < 0 && !outs.empty()) pick = 0;
        selectOutput(pick);
    } else {
        outputErr_ = err;
    }
    setGainDb(0.f);
    dirty_ = false;
    preview_.start();
    timelineChanged();
    return true;
}

void App::shutdown() {
    importCancel_ = true;
    exportCancel_ = true;
    if (importThread_.joinable()) importThread_.join();
    if (exportThread_.joinable()) exportThread_.join();
    stopLutScan();
    preview_.stop();
    eng_.shutdown();
    previewTex_.release();
    for (auto& [k, t] : thumbs_) t.release();
    thumbs_.clear();
}

// As fontes ficam embutidas no .exe (recursos RCDATA), então o executável é um arquivo só.
static bool fontResource(int id, void*& data, int& size) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /*RT_RCDATA*/);
    if (!r) return false;
    HGLOBAL g = LoadResource(nullptr, r);
    data = g ? LockResource(g) : nullptr;
    size = (int)SizeofResource(nullptr, r);
    return data && size > 0;
}

bool App::loadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    void *regular, *bold, *icons;
    int regularN, boldN, iconsN;
    if (!fontResource(IDR_FONT_REGULAR, regular, regularN) || !fontResource(IDR_FONT_BOLD, bold, boldN) ||
        !fontResource(IDR_FONT_ICONS, icons, iconsN)) {
        fUI_ = fBold_ = fSmall_ = fBig_ = fIcon_ = fIconLg_ = fIconXL_ = io.Fonts->AddFontDefault();
        return false;
    }
    static const ImWchar iconRanges[] = {ICON_MIN_FA, ICON_MAX_16_FA, 0};
    static const ImWchar textRanges[] = {0x0020, 0x00FF, 0x2013, 0x2014, 0x2022, 0x2022, 0x2026, 0x2026,
                                         0x2190, 0x2193, 0x221E, 0x221E, 0};
    auto add = [&](void* data, int n, float size, float iconSize) {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.FontDataOwnedByAtlas = false;  // a memória é do recurso do .exe
        ImFont* f = io.Fonts->AddFontFromMemoryTTF(data, n, size * S, &cfg, textRanges);
        if (iconSize > 0.f) {
            ImFontConfig ic;
            ic.MergeMode = true;
            ic.PixelSnapH = true;
            ic.FontDataOwnedByAtlas = false;
            ic.GlyphMinAdvanceX = iconSize * S;
            ic.GlyphOffset = ImVec2(0, 0.5f * S);
            io.Fonts->AddFontFromMemoryTTF(icons, iconsN, iconSize * S, &ic, iconRanges);
        }
        return f;
    };
    auto addIcons = [&](float size) {
        ImFontConfig ic;
        ic.PixelSnapH = true;
        ic.FontDataOwnedByAtlas = false;
        ic.GlyphMinAdvanceX = size * S;
        return io.Fonts->AddFontFromMemoryTTF(icons, iconsN, size * S, &ic, iconRanges);
    };
    fUI_ = add(regular, regularN, 15.f, 13.f);
    fBold_ = add(bold, boldN, 15.f, 13.f);
    fSmall_ = add(bold, boldN, 11.5f, 10.f);
    fBig_ = add(bold, boldN, 27.f, 0.f);
    fIcon_ = addIcons(15.f);
    fIconLg_ = addIcons(19.f);
    fIconXL_ = addIcons(30.f);
    io.FontDefault = fUI_;
    return true;
}

void App::setupStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0.f;
    st.FrameRounding = 6.f;
    st.PopupRounding = 8.f;
    st.GrabRounding = 6.f;
    st.ScrollbarRounding = 6.f;
    st.FramePadding = ImVec2(10, 7);
    st.ItemSpacing = ImVec2(8, 6);
    st.WindowPadding = ImVec2(10, 10);
    st.PopupBorderSize = 1.f;
    st.FrameBorderSize = 0.f;
    st.WindowBorderSize = 0.f;
    st.SelectableTextAlign = ImVec2(0, 0.5f);
    st.ScaleAllSizes(S);
}

void App::applyColors() {
    C::applyTheme();
    ImGuiStyle& st = ImGui::GetStyle();
    st.FrameBorderSize = 1.f;  // no fundo claro os campos precisam de contorno
    ImVec4* c = st.Colors;
    auto v = [](ImU32 u) { return ImGui::ColorConvertU32ToFloat4(u); };
    c[ImGuiCol_Text] = v(C::text);
    c[ImGuiCol_TextDisabled] = v(C::dim);
    c[ImGuiCol_WindowBg] = v(C::bg);
    c[ImGuiCol_ChildBg] = v(C::panel);
    c[ImGuiCol_PopupBg] = v(C::panel2);
    c[ImGuiCol_Border] = v(C::border);
    c[ImGuiCol_FrameBg] = v(C::panel2);
    c[ImGuiCol_FrameBgHovered] = v(C::panel3);
    c[ImGuiCol_FrameBgActive] = v(C::hover);
    c[ImGuiCol_Button] = v(C::panel3);
    c[ImGuiCol_ButtonHovered] = v(C::hover);
    c[ImGuiCol_ButtonActive] = v(C::accent);
    c[ImGuiCol_Header] = v(withAlpha(C::accent, 0.30f));
    c[ImGuiCol_HeaderHovered] = v(withAlpha(C::accent, 0.45f));
    c[ImGuiCol_HeaderActive] = v(withAlpha(C::accent, 0.60f));
    c[ImGuiCol_CheckMark] = v(C::accent);
    c[ImGuiCol_ScrollbarBg] = v(C::panel);
    c[ImGuiCol_ScrollbarGrab] = v(C::panel3);
    c[ImGuiCol_ScrollbarGrabHovered] = v(C::hover);
    c[ImGuiCol_ScrollbarGrabActive] = v(C::accent);
    c[ImGuiCol_Separator] = v(C::border);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.08f, 0.11f, 0.18f, 0.35f);
}

ImVec4 App::clearColor() const { return ImGui::ColorConvertU32ToFloat4(C::bg); }

// Preferências do usuário em %APPDATA%\SimpleVideoEditor\settings.ini
static fs::path settingsPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    fs::path dir = (n > 0 && n < MAX_PATH) ? fs::path(buf) / L"SimpleVideoEditor" : fs::path(exeDir());
    return dir / L"settings.ini";
}

void App::loadSettings() {
    std::ifstream f(settingsPath());
    std::string line;
    while (std::getline(f, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        const char* v = line.c_str() + eq + 1;
        if (k == "timelineHeight") timelineH_ = std::clamp(std::strtof(v, nullptr), kTimelineMinH, 2000.f);
        else if (k == "exportFormat") exportFormat_ = std::clamp(std::atoi(v), 0, 1);
        else if (k == "sideTab") sideTab_ = std::clamp(std::atoi(v), 0, 1);
        else if (k == "lutFolder") lutFolder_ = Media::fromUtf8(v);
    }
}

void App::saveSettings() {
    std::error_code ec;
    fs::path p = settingsPath();
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p);
    f << "timelineHeight=" << timelineH_ << "\n"
      << "exportFormat=" << exportFormat_ << "\n"
      << "sideTab=" << sideTab_ << "\n"
      << "lutFolder=" << Media::toUtf8(lutFolder_) << "\n";
}

// ============================================================================
// Transporte
// ============================================================================
void App::tick() {
    if (eng_.isPlaying()) playhead_ = eng_.position();
    if (importing_ && importDone_) finishImport();
    if (!importing_ && !importQueue_.empty() && !exporting_) startNextImport();
    if (exporting_ && exportDone_) {
        exportThread_.join();
        exporting_ = false;
        if (exportOk_)
            toast("Exportado: " + Media::toUtf8(fs::path(exportPath_).filename().wstring()));
        else
            toast(exportErr_, !exportCancel_);
        exportCancel_ = false;
        if (closeAfterExport_) {
            closeAfterExport_ = false;
            requestAction(PendingAction::Close);
        }
    }
}

void App::timelineChanged() {
    eng_.setEnd(contentEnd());
    preview_.setTimeline(video_, sources_);
}

void App::seek(int64_t t) {
    playhead_ = std::max<int64_t>(0, t);
    eng_.seek(playhead_);
}

void App::stepFrames(int n) {
    if (eng_.isPlaying()) eng_.stop();
    const int64_t ft = frameTicks();
    // vai para o início do quadro vizinho (alinhado à grade de quadros do projeto)
    int64_t idx = (playhead_ + (n > 0 ? 0 : ft - 1)) / ft + n;
    seek(std::max<int64_t>(0, idx * ft));
}

void App::togglePlay() {
    if (eng_.isPlaying()) {
        eng_.stop();
        playhead_ = eng_.position();
        return;
    }
    if (contentEnd() <= 0) {
        toast("Nada para tocar ainda \xE2\x80\x94 importe um vídeo (Ctrl+I).");
        return;
    }
    if (!eng_.outputOpen()) toast("Nenhuma saída de áudio aberta: o vídeo toca sem som.", true);
    if (playhead_ >= contentEnd()) playhead_ = 0;
    eng_.setEnd(contentEnd());
    eng_.play(playhead_);
}

// ============================================================================
// Edição
// ============================================================================
void App::pushUndo() {
    undo_.push_back({video_, audio_});
    redo_.clear();
    while (undo_.size() > 200) undo_.erase(undo_.begin());
}

void App::applySnapshot(Snapshot&& s) {
    {
        std::lock_guard<std::mutex> lk(eng_.mutex());
        video_ = std::move(s.video);
        audio_ = std::move(s.audio);
    }
    hasSel_ = false;
    dirty_ = true;
    timelineChanged();
}

void App::undo() {
    if (busy() || undo_.empty() || drag_ != Drag::None) return;
    Snapshot s = std::move(undo_.back());
    undo_.pop_back();
    redo_.push_back({video_, audio_});
    applySnapshot(std::move(s));
}

void App::redo() {
    if (busy() || redo_.empty() || drag_ != Drag::None) return;
    Snapshot s = std::move(redo_.back());
    redo_.pop_back();
    undo_.push_back({video_, audio_});
    applySnapshot(std::move(s));
}

// Troca as faixas pelas versões editadas (com desfazer). false = nada mudou.
static bool sameLanes(const Lane& a, const Lane& b) { return a == b; }

void App::splitAtPlayhead() {
    if (busy()) return;
    Lane v = video_, a = audio_;
    int lanes = hasSel_ ? selLanes_ : (kVideo | kAudio);
    if (!hasSel_ && !selClips_.empty() && !syncMode_) {
        lanes = 0;
        for (auto& s : selClips_) lanes |= s.lane;
    }
    bool any = false;
    if (lanes & kVideo) any |= TL::split(v, playhead_);
    if (lanes & kAudio) any |= TL::split(a, playhead_);
    if (!any) {
        toast("Não há clipe sob o cursor para dividir.");
        return;
    }
    pushUndo();
    {
        std::lock_guard<std::mutex> lk(eng_.mutex());
        video_ = std::move(v);
        audio_ = std::move(a);
    }
    dirty_ = true;
    timelineChanged();
}

void App::deleteSelection(bool ripple) {
    if (busy()) return;
    if (!hasSel_ && !selClips_.empty()) {  // clipes selecionados: apaga só eles
        Lane v = video_, au = audio_;
        std::vector<LaneClip> sel = selClips_;
        std::sort(sel.begin(), sel.end(), [](const LaneClip& x, const LaneClip& y) { return x.c.start > y.c.start; });
        int64_t first = INT64_MAX;
        for (const LaneClip& s : sel) {
            Lane& L = s.lane == kVideo ? v : au;
            auto it = std::find(L.clips.begin(), L.clips.end(), s.c);
            if (it == L.clips.end()) continue;
            L.clips.erase(it);
            if (ripple) TL::erase(L, s.c.start, s.c.end(), true);  // puxa o que vem depois
            first = std::min(first, s.c.start);
        }
        selClips_.clear();
        syncMode_ = false;
        if (first == INT64_MAX) return;
        pushUndo();
        {
            std::lock_guard<std::mutex> lk(eng_.mutex());
            video_ = std::move(v);
            audio_ = std::move(au);
        }
        dirty_ = true;
        timelineChanged();
        seek(std::max<int64_t>(0, first));
        return;
    }
    if (!hasSel_) return;
    const int64_t a = std::min(selA_, selB_), b = std::max(selA_, selB_);
    if (b <= a) return;
    Lane v = video_, au = audio_;
    if (selLanes_ & kVideo) TL::erase(v, a, b, ripple);
    if (selLanes_ & kAudio) TL::erase(au, a, b, ripple);
    if (sameLanes(v, video_) && sameLanes(au, audio_)) {
        hasSel_ = false;
        return;
    }
    pushUndo();
    {
        std::lock_guard<std::mutex> lk(eng_.mutex());
        video_ = std::move(v);
        audio_ = std::move(au);
    }
    hasSel_ = false;
    dirty_ = true;
    timelineChanged();
    seek(a);
}

void App::copySelection(bool cut) {
    if (busy()) return;
    if (!hasSel_ && !selClips_.empty()) {  // clipes selecionados: copia o trecho que eles ocupam
        int64_t a = INT64_MAX, b = INT64_MIN;
        int lanes = 0;
        for (auto& s : selClips_) {
            a = std::min(a, std::max<int64_t>(0, s.c.start));
            b = std::max(b, s.c.end());
            lanes |= s.lane;
        }
        if (b <= a) return;
        selClips_.clear();
        hasSel_ = true;
        selA_ = a;
        selB_ = b;
        selLanes_ = lanes;
    }
    if (!hasSel_) return;
    const int64_t a = std::min(selA_, selB_), b = std::max(selA_, selB_);
    if (b <= a) return;
    clip_.video = (selLanes_ & kVideo) ? TL::extract(video_, a, b) : std::vector<Clip>{};
    clip_.audio = (selLanes_ & kAudio) ? TL::extract(audio_, a, b) : std::vector<Clip>{};
    clip_.len = b - a;
    clip_.lanes = selLanes_;
    if (cut) {
        deleteSelection(false);
        toast("Trecho recortado \xE2\x80\x94 posicione o cursor e use Ctrl+V para colar.");
    } else {
        toast("Trecho copiado \xE2\x80\x94 posicione o cursor e use Ctrl+V para colar.");
    }
}

void App::paste() {
    if (clip_.lanes == 0 || clip_.len <= 0 || busy()) return;
    const int64_t at = playhead_;
    auto shifted = [&](const std::vector<Clip>& in) {
        std::vector<Clip> out = in;
        for (Clip& c : out) c.start += at;
        return out;
    };
    Lane v = video_, a = audio_;
    if (clip_.lanes & kVideo) {
        TL::erase(v, at, at + clip_.len, false);  // o trecho colado ocupa todo o espaço, mesmo onde estava vazio
        TL::overwrite(v, shifted(clip_.video));
    }
    if (clip_.lanes & kAudio) {
        TL::erase(a, at, at + clip_.len, false);
        TL::overwrite(a, shifted(clip_.audio));
    }
    pushUndo();
    {
        std::lock_guard<std::mutex> lk(eng_.mutex());
        video_ = std::move(v);
        audio_ = std::move(a);
    }
    hasSel_ = true;
    selA_ = at;
    selB_ = at + clip_.len;
    selLanes_ = clip_.lanes;
    dirty_ = true;
    timelineChanged();
    seek(at + clip_.len);
}

void App::selectAll() {
    if (contentEnd() <= 0) return;
    selClips_.clear();
    hasSel_ = true;
    selA_ = 0;
    selB_ = contentEnd();
    selLanes_ = kVideo | kAudio;
}

bool App::isSelected(int lane, const Clip& c) const {
    for (const LaneClip& s : selClips_)
        if (s.lane == lane && s.c == c) return true;
    return false;
}

// "Mover tudo": seleciona todos os clipes das duas faixas para arrastar juntos, podendo passar antes do 0
// (o que fica antes do 0 não é apagado, só não aparece na reprodução nem no arquivo exportado).
void App::toggleSync() {
    if (busy()) return;
    syncMode_ = !syncMode_;
    selClips_.clear();
    hasSel_ = false;
    if (syncMode_) {
        for (const Clip& c : video_.clips) selClips_.push_back({kVideo, c});
        for (const Clip& c : audio_.clips) selClips_.push_back({kAudio, c});
        toast("Mover tudo: arraste qualquer clipe para mover vídeo e áudio juntos (pode passar antes do 0). Esc ou M para sair.");
    }
}

// Escolhe a pasta de LUTs; a lista aparece no painel lateral, cada uma com uma prévia do quadro atual.
void App::loadLut() {
    if (busy()) return;
    const std::wstring dir = Project::folderDialog(hwnd_, L"Escolha a pasta com as LUTs (.cube)", lutFolder_);
    ImGui::GetIO().ClearInputKeys();
    if (dir.empty()) return;
    lutFolder_ = dir;
    saveSettings();
    startLutScan(dir);
}

void App::stopLutScan() {
    lutCancel_ = true;
    if (lutThread_.joinable()) lutThread_.join();
    lutCancel_ = false;
    std::lock_guard<std::mutex> lk(lutMx_);
    for (LutItem& it : lutItems_) it.tex.release();
    lutItems_.clear();
    lutBaseTex_.release();
    lutPreviewKey_.clear();
}

// Lê as .cube da pasta em segundo plano (as prévias são feitas depois, na thread da interface).
void App::startLutScan(const std::wstring& folder) {
    stopLutScan();
    lutFolderName_ = Media::toUtf8(fs::path(folder).filename().wstring());
    if (lutFolderName_.empty()) lutFolderName_ = Media::toUtf8(folder);
    std::vector<std::wstring> files;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(folder, ec)) {
        std::wstring ext = e.path().extension().wstring();
        for (auto& c : ext) c = (wchar_t)towlower(c);
        if (e.is_regular_file(ec) && ext == L".cube") files.push_back(e.path().wstring());
    }
    std::sort(files.begin(), files.end(), [](const std::wstring& x, const std::wstring& y) {
        return _wcsicmp(fs::path(x).filename().c_str(), fs::path(y).filename().c_str()) < 0;
    });
    lutTotal_ = (int)files.size();
    lutDone_ = 0;
    lutThread_ = std::thread([this, files] {
        for (const std::wstring& f : files) {
            if (lutCancel_) return;
            auto l = std::make_shared<Lut3D>();
            std::string err;
            if (Img::loadCube(f, *l, err)) {
                l->name = Media::toUtf8(fs::path(f).filename().wstring());
                LutItem it;
                it.lut = l;
                std::lock_guard<std::mutex> lk(lutMx_);
                lutItems_.push_back(std::move(it));
            }
            ++lutDone_;
        }
    });
}

// Refaz as miniaturas das LUTs quando o quadro, os ajustes ou a rotação mudam (no máximo ~4x por segundo).
void App::updateLutPreviews() {
    if (lutFolder_.empty()) return;
    std::lock_guard<std::mutex> lk(lutMx_);
    char key[160];
    snprintf(key, sizeof key, "%llu|%d|%zu|%g %g %g %g %g %g %g", (unsigned long long)frameGen_, rotation_, lutItems_.size(),
             adjust_.exposure, adjust_.contrast, adjust_.shadows, adjust_.highlights, adjust_.saturation, adjust_.temperature,
             adjust_.tint);
    if (lutPreviewKey_ == key || time_ - lutPreviewT_ < 0.25) return;
    lutPreviewKey_ = key;
    lutPreviewT_ = time_;
    if (frame_.black || frame_.w <= 0 || frame_.h <= 0) {
        lutBase_.clear();
        lutBaseW_ = lutBaseH_ = 0;
        return;
    }
    // quadro reduzido (média da área), girado como no preview
    const int maxSide = (int)(96 * S);
    const double k = std::min(1.0, (double)maxSide / std::max(frame_.w, frame_.h));
    const int w = std::max(2, (int)(frame_.w * k)), h = std::max(2, (int)(frame_.h * k));
    std::vector<uint8_t> reduced((size_t)w * h * 4);
    for (int y = 0; y < h; ++y) {
        const int y0 = y * frame_.h / h, y1 = std::max(y0 + 1, (y + 1) * frame_.h / h);
        for (int x = 0; x < w; ++x) {
            const int x0 = x * frame_.w / w, x1 = std::max(x0 + 1, (x + 1) * frame_.w / w);
            unsigned sum[4] = {0, 0, 0, 0}, n = 0;
            for (int yy = y0; yy < y1; ++yy)
                for (int xx = x0; xx < x1; ++xx, ++n) {
                    const uint8_t* p = &frame_.rgba[((size_t)yy * frame_.w + xx) * 4];
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                }
            for (int c = 0; c < 4; ++c) reduced[((size_t)y * w + x) * 4 + c] = (uint8_t)(sum[c] / n);
        }
    }
    Img::rotate(reduced.data(), w, h, rotation_, lutBase_, lutBaseW_, lutBaseH_);
    std::vector<uint8_t> img;
    Img::ColorPipe pipe;
    for (int i = -1; i < (int)lutItems_.size(); ++i) {  // -1 = sem LUT
        img = lutBase_;
        Img::prepare(adjust_, i < 0 ? nullptr : lutItems_[i].lut.get(), pipe);
        if (Img::active(pipe)) Img::process(img.data(), img.size() / 4, pipe);
        uploadTexture(i < 0 ? lutBaseTex_ : lutItems_[i].tex, img.data(), lutBaseW_, lutBaseH_, false);
    }
}

// Seção "LUT" do painel de vídeo: pasta + lista (Sem LUT e cada .cube), clique aplica.
void App::drawLutList(float x, float w, float& y, bool enabled) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    text(dl, fSmall_, ImVec2(x + 2 * S, y), C::dim, "LUT");
    y += 20 * S;
    // pasta
    {
        const float rowH = 34 * S;
        const ImVec2 la(x, y), lb(x + w, y + rowH);
        ImGui::SetCursorScreenPos(la);
        const bool clicked = ImGui::InvisibleButton("##lutdir", ImVec2(w, rowH));
        const bool hov = ImGui::IsItemHovered() && enabled;
        if (ImGui::IsItemHovered())
            ImGui::SetItemTooltip(lutFolder_.empty() ? "Escolha a pasta com as suas LUTs (.cube)"
                                                     : "%s\nClique para escolher outra pasta", Media::toUtf8(lutFolder_).c_str());
        if (clicked && enabled) loadLut();
        dl->AddRectFilled(la, lb, hov ? C::panel3 : C::panel2, 8 * S);
        dl->AddRect(la, lb, C::border, 8 * S);
        const ImU32 fg = enabled ? C::text : C::faint;
        textCentered(dl, fIcon_, la, ImVec2(la.x + 34 * S, lb.y), fg, ICON_FA_FOLDER_OPEN);
        std::string t = lutFolder_.empty() ? std::string("Escolher pasta de LUTs...") : lutFolderName_;
        const int total = lutTotal_, done = lutDone_;
        if (!lutFolder_.empty() && done < total) t += "  (lendo " + std::to_string(done) + "/" + std::to_string(total) + ")";
        dl->PushClipRect(la, ImVec2(lb.x - 8 * S, lb.y), true);
        text(dl, fUI_, ImVec2(la.x + 34 * S, la.y + (rowH - fUI_->FontSize) * 0.5f), fg, t.c_str());
        dl->PopClipRect();
        y += rowH + 8 * S;
    }
    if (lutFolder_.empty()) return;

    updateLutPreviews();
    std::lock_guard<std::mutex> lk(lutMx_);
    const float rowH = 46 * S, thW = 64 * S, thH = 36 * S;
    const std::wstring activePath = cube_ ? cube_->path : std::wstring();
    auto row = [&](int i, const char* name, const Texture& tex, bool active) {
        const ImVec2 ra(x, y), rb(x + w, y + rowH);
        ImGui::SetCursorScreenPos(ra);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##lutrow", ImVec2(w, rowH));
        const bool hov = ImGui::IsItemHovered() && enabled;
        if (ImGui::IsItemHovered() && i >= 0)
            ImGui::SetItemTooltip("%s\nPasse o mouse para ver no preview; clique para usar", name);
        ImGui::PopID();
        if (hov) {  // prévia ao passar o mouse
            lutHoverOn_ = true;
            lutHover_ = i < 0 ? nullptr : lutItems_[i].lut;
        }
        if (clicked && enabled && !active) {
            cube_ = i < 0 ? nullptr : lutItems_[i].lut;
            dirty_ = true;
        }
        if (active) dl->AddRectFilled(ra, rb, withAlpha(C::accent, 0.10f), 8 * S);
        else if (hov) dl->AddRectFilled(ra, rb, C::panel3, 8 * S);
        if (active) dl->AddRect(ra, rb, withAlpha(C::accent, 0.7f), 8 * S, 0, 1.5f * S);
        const ImVec2 ta(ra.x + 5 * S, ra.y + (rowH - thH) * 0.5f), tb(ta.x + thW, ta.y + thH);
        dl->AddRectFilled(ta, tb, C::screen, 4 * S);
        if (tex.srv) {
            int fx, fy, fw, fh;
            Img::fit(tex.w, tex.h, (int)thW, (int)thH, fx, fy, fw, fh);
            dl->AddImageRounded(tex.id(), ImVec2(ta.x + fx, ta.y + fy), ImVec2(ta.x + fx + fw, ta.y + fy + fh), ImVec2(0, 0),
                                ImVec2(1, 1), enabled ? C::white : withAlpha(C::white, 0.5f), 3 * S);
        }
        const ImU32 fg = !enabled ? C::faint : active ? C::accent : C::text;
        dl->PushClipRect(ImVec2(tb.x + 10 * S, ra.y), ImVec2(rb.x - (active ? 28 : 8) * S, rb.y), true);
        text(dl, active ? fBold_ : fUI_, ImVec2(tb.x + 12 * S, ra.y + (rowH - fUI_->FontSize) * 0.5f), fg, name);
        dl->PopClipRect();
        if (active) textCentered(dl, fSmall_, ImVec2(rb.x - 28 * S, ra.y), ImVec2(rb.x - 6 * S, rb.y), C::accent, ICON_FA_CHECK);
        y += rowH + 2 * S;
    };
    row(-1, "Sem LUT", lutBaseTex_, !cube_);
    bool activeListed = !cube_;
    for (int i = 0; i < (int)lutItems_.size(); ++i) {
        const LutItem& it = lutItems_[i];
        const bool active = cube_ && it.lut->path == activePath;
        activeListed |= active;
        std::string name = it.lut->name;
        if (name.size() > 5) name.resize(name.size() - 5);  // sem ".cube"
        row(i, name.c_str(), it.tex, active);
    }
    if (cube_ && !activeListed) {  // LUT do projeto que não está nesta pasta
        const std::string t = "Em uso: " + cube_->name + " (outra pasta)";
        dl->PushClipRect(ImVec2(x, y), ImVec2(x + w, y + 20 * S), true);
        text(dl, fSmall_, ImVec2(x + 4 * S, y + 2 * S), C::accent, t.c_str());
        dl->PopClipRect();
        y += 22 * S;
    }
    if (lutDone_ >= lutTotal_ && lutItems_.empty()) {
        text(dl, fSmall_, ImVec2(x + 4 * S, y + 2 * S), C::dim,
             lutTotal_ == 0 ? "Nenhum arquivo .cube nesta pasta." : "Nenhuma LUT desta pasta pôde ser lida.");
        y += 22 * S;
    }
}

void App::rotate(int delta) {
    if (projW_ <= 0) return;
    rotation_ = ((rotation_ + delta) % 360 + 360) % 360;
    dirty_ = true;
}

// ============================================================================
// Importação
// ============================================================================
void App::importMedia() {
    if (exporting_) return;
    auto files = Project::openMultiDialog(hwnd_, Project::mediaFilter(), L"Importar vídeos e áudios");
    ImGui::GetIO().ClearInputKeys();
    if (!files.empty()) queueImport(files);
}

void App::dropFiles(const std::vector<std::wstring>& files) {
    // um projeto solto na janela é aberto; mídias são importadas
    for (const auto& f : files) {
        std::wstring ext = fs::path(f).extension().wstring();
        for (auto& c : ext) c = (wchar_t)towlower(c);
        if (ext == L".svproj") {
            toast("Para abrir um projeto, use Abrir (Ctrl+O).");
            return;
        }
    }
    if (exporting_) return;
    queueImport(files);
}

void App::queueImport(const std::vector<std::wstring>& files) {
    int added = 0;
    std::string rejected;
    for (const auto& f : files) {
        if (Media::isSupportedFile(f)) {
            importQueue_.push_back({f, -1});
            ++added;
        } else if (rejected.empty()) {
            rejected = Media::toUtf8(fs::path(f).filename().wstring());
        }
    }
    importTotal_ += added;
    if (!rejected.empty()) toast("Formato não suportado: " + rejected, true);
}

void App::startNextImport() {
    importing_item_ = importQueue_.front();
    importQueue_.pop_front();
    importing_ = true;
    importDone_ = false;
    importCancel_ = false;
    importProgress_ = 0.f;
    importResult_ = std::make_shared<Source>();
    if (importThread_.joinable()) importThread_.join();
    auto res = importResult_;
    const std::wstring path = importing_item_.path;
    importThread_ = std::thread([this, res, path] {
        std::string err;
        importOk_ = Media::import(path, *res, &importProgress_, &importCancel_, err);
        importErr_ = err;
        importDone_ = true;
    });
}

void App::finishImport() {
    importThread_.join();
    importing_ = false;
    ++importIndex_;
    const ImportItem item = importing_item_;
    if (importOk_) {
        std::shared_ptr<Source> s = importResult_;
        int idx;
        {
            std::lock_guard<std::mutex> lk(eng_.mutex());
            if (item.slot >= 0 && item.slot < (int)sources_.size()) {
                sources_[item.slot] = s;
                idx = item.slot;
            } else {
                sources_.push_back(s);
                idx = (int)sources_.size() - 1;
            }
        }
        if (s->hasVideo && projW_ <= 0) {  // o primeiro vídeo define o tamanho e a taxa de quadros do projeto
            projW_ = s->width;
            projH_ = s->height;
            fpsNum_ = s->fpsNum;
            fpsDen_ = s->fpsDen;
        }
        if (item.slot < 0) placeSource(idx);
    } else {
        const std::string name = Media::toUtf8(fs::path(item.path).filename().wstring());
        if (importCancel_) {
            importQueue_.clear();
            toast("Importação cancelada.");
        } else {
            toast(name + ": " + importErr_, true);
        }
        if (item.slot >= 0) {  // mídia do projeto que não abriu: tira os clipes dela
            std::lock_guard<std::mutex> lk(eng_.mutex());
            for (Lane* l : {&video_, &audio_})
                l->clips.erase(std::remove_if(l->clips.begin(), l->clips.end(), [&](const Clip& c) { return c.src == item.slot; }),
                               l->clips.end());
        }
    }
    importResult_.reset();
    if (importQueue_.empty()) importTotal_ = importIndex_ = 0;
    timelineChanged();
}

// Coloca uma mídia recém-importada na linha do tempo.
void App::placeSource(int idx) {
    const Source* s = source(idx);
    if (!s) return;
    const bool wasEmpty = contentEnd() == 0;
    pushUndo();
    {
        std::lock_guard<std::mutex> lk(eng_.mutex());
        if (s->hasVideo) {
            // vídeo: entra no fim do que já existe, com o áudio dele alinhado embaixo
            const int64_t start = contentEnd();
            TL::overwrite(video_, {Clip{idx, start, 0, s->duration}});
            if (s->hasAudio) TL::overwrite(audio_, {Clip{idx, start, 0, s->duration}});
        } else {
            // só áudio (ex.: uma música): entra na faixa de áudio, a partir do cursor
            TL::overwrite(audio_, {Clip{idx, playhead_, 0, s->duration}});
        }
    }
    dirty_ = true;
    timelineChanged();
    if (wasEmpty) {
        zoomFit();
        seek(0);
    }
    if (s->hasVideo && (s->width != projW_ || s->height != projH_))
        toast(s->name + ": tamanho diferente do projeto \xE2\x80\x94 será encaixado com faixas pretas.");
    else if (!s->hasVideo)
        toast("Áudio colocado no cursor: " + s->name);
    else
        toast("Importado: " + s->name);
}

// ============================================================================
// Projeto / arquivos
// ============================================================================
static std::wstring projectFilter() {
    std::wstring f = L"Projeto Simple Video Editor (*.svproj)";
    f.push_back(0);
    f += L"*.svproj";
    f.push_back(0);
    f.push_back(0);
    return f;
}

void App::requestAction(PendingAction a) {
    eng_.stop();
    if (dirty_) {
        pending_ = a;
        confirmOpen_ = true;
        return;
    }
    runAction(a);
}

void App::runAction(PendingAction a) {
    switch (a) {
        case PendingAction::New:  // primeiro pergunta o nome; o projeto só é criado ao confirmar
            nameBuf_[0] = 0;
            nameErr_.clear();
            nameOpen_ = true;
            break;
        case PendingAction::Open: doOpenProject(); break;
        case PendingAction::Close: closeNow_ = true; break;
        default: break;
    }
}

void App::newProject() {
    if (busy()) return;
    requestAction(PendingAction::New);
}
void App::openProject() {
    if (busy()) return;
    requestAction(PendingAction::Open);
}

void App::clearProject() {
    eng_.stop();
    importQueue_.clear();
    {
        std::lock_guard<std::mutex> lk(eng_.mutex());
        video_ = Lane{};
        audio_ = Lane{};
        sources_.clear();
    }
    for (auto& [k, t] : thumbs_) t.release();
    thumbs_.clear();
    projW_ = projH_ = 0;
    fpsNum_ = 30;
    fpsDen_ = 1;
    rotation_ = 0;
    adjust_ = VideoAdjust{};
    cube_.reset();
    syncMode_ = false;
    selClips_.clear();
    undo_.clear();
    redo_.clear();
    path_.clear();
    hasSel_ = false;
    viewStart_ = 0;
    tpp_ = 2000;
    setGainDb(0.f);
    seek(0);
    dirty_ = false;
    timelineChanged();
}

void App::doNewProject() { clearProject(); }

void App::doOpenProject() {
    std::wstring p = Project::openDialog(hwnd_, projectFilter(), L"Abrir projeto");
    ImGui::GetIO().ClearInputKeys();
    if (p.empty()) return;
    ProjectData pd;
    std::string err;
    if (!Project::load(p, pd, err)) {
        toast(err, true);
        return;
    }
    // confere se as mídias continuam no lugar; se não, pergunta onde estão
    for (auto& src : pd.sources) {
        std::error_code ec;
        if (fs::exists(src, ec)) continue;
        std::wstring name = fs::path(src).filename().wstring();
        std::wstring title = L"Onde está \"" + name + L"\"?";
        std::wstring found = Project::openDialog(hwnd_, Project::mediaFilter(), title.c_str());
        ImGui::GetIO().ClearInputKeys();
        if (!found.empty()) src = found;
    }
    clearProject();
    {
        std::lock_guard<std::mutex> lk(eng_.mutex());
        sources_.assign(pd.sources.size(), nullptr);
        video_ = pd.video;
        audio_ = pd.audio;
    }
    for (int i = 0; i < (int)pd.sources.size(); ++i) importQueue_.push_back({pd.sources[i], i});
    importTotal_ = (int)pd.sources.size();
    importIndex_ = 0;
    projW_ = pd.width;
    projH_ = pd.height;
    fpsNum_ = pd.fpsNum;
    fpsDen_ = pd.fpsDen;
    rotation_ = pd.rotation;
    adjust_ = pd.adjust;
    if (!pd.lutPath.empty()) {
        auto l = std::make_shared<Lut3D>();
        std::string lerr;
        if (Img::loadCube(pd.lutPath, *l, lerr)) {
            l->name = Media::toUtf8(fs::path(pd.lutPath).filename().wstring());
            cube_ = l;
        } else {
            toast("LUT do projeto não carregada: " + lerr, true);
        }
    }
    setGainDb(pd.gainDb);
    const auto& outs = eng_.outputs();
    for (int i = 0; i < (int)outs.size(); ++i)
        if (outs[i].name == pd.outputName && i != outIdx_) selectOutput(i);
    viewStart_ = std::max(0.0, pd.viewStart);
    tpp_ = std::clamp(pd.ticksPerPixel, 1.0, 1e7);
    seek(pd.playhead);
    path_ = p;
    projectName_ = Media::toUtf8(fs::path(p).stem().wstring());
    projectNamed_ = true;
    dirty_ = false;
    timelineChanged();
    toast("Projeto aberto: " + Media::toUtf8(fs::path(p).filename().wstring()));
}

bool App::saveProject(bool saveAs) {
    if (busy()) {
        toast("Espere a importação/exportação terminar para salvar.");
        return false;
    }
    std::wstring p = path_;
    if (saveAs || p.empty()) {
        std::wstring initial = !path_.empty() ? path_ : projectNamed_ ? Media::fromUtf8(projectName_) + L".svproj" : std::wstring();
        p = Project::saveDialog(hwnd_, projectFilter(), L"svproj", initial);
        ImGui::GetIO().ClearInputKeys();
        if (p.empty()) return false;
    }
    ProjectData pd;
    for (auto& s : sources_) pd.sources.push_back(s ? s->path : std::wstring());
    pd.video = video_;
    pd.audio = audio_;
    pd.width = projW_;
    pd.height = projH_;
    pd.fpsNum = fpsNum_;
    pd.fpsDen = fpsDen_;
    pd.rotation = rotation_;
    pd.gainDb = gainDb_;
    pd.adjust = adjust_;
    if (cube_) pd.lutPath = cube_->path;
    if (outIdx_ >= 0 && outIdx_ < (int)eng_.outputs().size()) pd.outputName = eng_.outputs()[outIdx_].name;
    pd.playhead = playhead_;
    pd.viewStart = viewStart_;
    pd.ticksPerPixel = tpp_;
    std::string err;
    if (!Project::save(p, pd, err)) {
        toast(err, true);
        return false;
    }
    path_ = p;
    projectName_ = Media::toUtf8(fs::path(p).stem().wstring());
    projectNamed_ = true;
    dirty_ = false;
    toast("Projeto salvo.");
    return true;
}

void App::exportVideo() {
    if (busy()) return;
    eng_.stop();
    if (projW_ <= 0 || video_.empty()) {
        toast("Não há vídeo para exportar \xE2\x80\x94 importe um vídeo primeiro.", true);
        return;
    }
    exportDialogOpen_ = true;
}

void App::startExport() {
    const bool mp4 = exportFormat_ == kExportMp4;
    std::wstring base = path_.empty() ? Media::fromUtf8(projectName_) : fs::path(path_).stem().wstring();
    std::wstring filter = mp4 ? std::wstring(L"Vídeo MP4 (*.mp4)") : std::wstring(L"Vídeo sem perdas MKV (*.mkv)");
    filter.push_back(0);
    filter += mp4 ? L"*.mp4" : L"*.mkv";
    filter.push_back(0);
    filter.push_back(0);
    std::wstring p = Project::saveDialog(hwnd_, filter, mp4 ? L"mp4" : L"mkv", base);
    ImGui::GetIO().ClearInputKeys();
    if (p.empty()) return;
    fs::path fp(p);
    const std::wstring want = mp4 ? L".mp4" : L".mkv";
    std::string ext = lower(Media::toUtf8(fp.extension().wstring()));
    if (ext == ".mp4" || ext == ".mkv") fp.replace_extension(want);
    else if (Media::fromUtf8(ext) != want) fp += want;

    auto job = std::make_shared<ExportJob>();
    job->path = fp.wstring();
    job->format = exportFormat_;
    job->video = video_;
    job->audio = audio_;
    job->sources = sources_;
    job->adjust = adjust_;
    job->cube = cube_;
    job->rotation = rotation_;
    job->width = projW_;
    job->height = projH_;
    job->fpsNum = fpsNum_;
    job->fpsDen = fpsDen_;
    job->gain = gainLinear();
    exportPath_ = job->path;
    exportProgress_ = 0.f;
    exportDone_ = false;
    exportCancel_ = false;
    exporting_ = true;
    if (exportThread_.joinable()) exportThread_.join();
    exportThread_ = std::thread([this, job] {
        std::string err;
        exportOk_ = Exporter::run(*job, &exportProgress_, &exportCancel_, err);
        exportErr_ = err;
        exportDone_ = true;
    });
}

// ----- Modais no visual do app -----
bool App::beginModal(const char* id, float width) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width * S, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * S, 22 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8 * S, 8 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0, 0, 0, 0));  // fundo próprio, com sombra
    bool open = ImGui::BeginPopupModal(id, nullptr,
                                       ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                           ImGuiWindowFlags_NoSavedSettings);
    if (!open) {
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(4);
        return false;
    }
    ImGui::PopStyleColor();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wa = ImGui::GetWindowPos(), wb(wa.x + ImGui::GetWindowWidth(), wa.y + ImGui::GetWindowHeight());
    dl->PushClipRectFullScreen();
    softShadow(dl, wa, wb, 16 * S, 24 * S, 0.11f, 6 * S);
    dl->AddRectFilled(wa, wb, C::panel, 16 * S);
    dl->PopClipRect();
    return true;
}

void App::endModal() {
    ImGui::EndPopup();
    ImGui::PopStyleVar(4);
}

void App::modalTitle(const char* title) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    text(dl, fBold_, ImGui::GetCursorScreenPos(), C::text, title);
    ImGui::Dummy(ImVec2(0, fBold_->FontSize + 4 * S));
}

bool App::modalButton(const char* label, float width, int style) {
    // style: 0 = neutro, 1 = principal (azul), 2 = perigo (vermelho), 3 = perigo discreto (contorno vermelho)
    const float h = 36 * S;
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (style == 1 || style == 2)
        softShadow(ImGui::GetWindowDrawList(), p, ImVec2(p.x + width, p.y + h), 8 * S, 5 * S, 0.07f, 2 * S);
    ImU32 bg, hov, act, fg, brd;
    switch (style) {
        case 1: bg = C::accent; hov = C::accentHi; act = C::accentDeep; fg = C::white; brd = 0; break;
        case 2: bg = C::rec; hov = withAlpha(C::rec, 0.88f); act = C::rec; fg = C::white; brd = 0; break;
        case 3: bg = C::panel; hov = C::dangerHover; act = C::dangerHeld; fg = C::rec; brd = withAlpha(C::rec, 0.55f); break;
        default: bg = C::panel3; hov = C::hover; act = C::hover; fg = C::text; brd = C::border; break;
    }
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(bg));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(hov));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(act));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(fg));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(brd));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, brd ? 1.f * S : 0.f);
    bool r = ImGui::Button(label, ImVec2(width, h));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    return r;
}

void App::modalText(const char* s, ImU32 color) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(color));
    ImGui::TextWrapped("%s", s);
    ImGui::PopStyleColor();
}

// Cartão grande de escolha (formato de exportação).
bool App::choiceCard(const char* id, const char* title, const char* line1, const char* line2, bool selected, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos(), e(p.x + size.x, p.y + size.y);
    bool clicked = ImGui::InvisibleButton(id, size);
    bool hov = ImGui::IsItemHovered();
    const float r = 12 * S;
    if (selected || hov) softShadow(dl, p, e, r, selected ? 8 * S : 6 * S, selected ? 0.09f : 0.06f, 2 * S);
    if (selected) {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(p, e, C::accent, r);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, e, C::accentHi, C::accentDeep);
    } else {
        dl->AddRectFilled(p, e, C::panel, r);
        dl->AddRect(p, e, hov ? C::faint : C::border, r, 0, 1.f * S);
    }
    const ImU32 fg = selected ? C::white : C::text, fgDim = selected ? withAlpha(C::white, 0.82f) : C::dim;
    if (selected) {  // marca de selecionado: círculo branco com "✓" desenhado
        const ImVec2 c(e.x - 22 * S, p.y + 22 * S);
        const float cr = 9 * S;
        dl->AddCircleFilled(c, cr, C::white, 24);
        const ImVec2 pts[3] = {ImVec2(c.x - 4.0f * S, c.y + 0.2f * S), ImVec2(c.x - 1.2f * S, c.y + 3.0f * S),
                               ImVec2(c.x + 4.2f * S, c.y - 2.8f * S)};
        dl->AddPolyline(pts, 3, C::accent, ImDrawFlags_None, 1.8f * S);
    }
    const float x = p.x + 20 * S;
    float y = p.y + 20 * S;
    text(dl, fBold_, ImVec2(x, y), fg, title);
    y += fBold_->FontSize + 10 * S;
    text(dl, fSmall_, ImVec2(x, y), fgDim, line1);
    y += fSmall_->FontSize + 5 * S;
    text(dl, fSmall_, ImVec2(x, y), fgDim, line2);
    return clicked;
}

void App::drawExportDialog() {
    static const char* kId = "##exportar";
    if (exportDialogOpen_) {
        ImGui::OpenPopup(kId);
        exportDialogOpen_ = false;
    }
    if (!beginModal(kId, 500.f)) return;
    const float w = ImGui::GetContentRegionAvail().x;
    modalTitle("Exportar vídeo");
    modalText("Escolha o formato do arquivo:", C::dim);
    ImGui::Dummy(ImVec2(0, 2 * S));

    const ImVec2 card((w - 12 * S) * 0.5f, 104 * S);
    bool go = false;
    if (choiceCard("##mp4", "MP4", "H.264 + AAC \xE2\x80\xA2 alta qualidade", "Para assistir e compartilhar",
                   exportFormat_ == kExportMp4, card))
        exportFormat_ = kExportMp4;
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) go = true;
    ImGui::SameLine(0, 12 * S);
    if (choiceCard("##lossless", "Sem perdas (MKV)", "FFV1 + FLAC \xE2\x80\xA2 nenhuma perda",
                   "Para arquivar ou editar depois", exportFormat_ == kExportLossless, card))
        exportFormat_ = kExportLossless;
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) go = true;

    // resumo
    ExportJob probe;
    probe.format = exportFormat_;
    probe.rotation = rotation_;
    probe.width = projW_;
    probe.height = projH_;
    int ow, oh;
    Exporter::outputSize(probe, ow, oh);
    char res[96];
    snprintf(res, sizeof res, "%d \xC3\x97 %d (%s)", ow, oh, lower(orientationName(ow, oh)).c_str());
    std::string info = "Duração " + fmtTime(contentEnd()) + "  \xE2\x80\xA2  " + res + "  \xE2\x80\xA2  " + fmtFps(fpsNum_, fpsDen_);
    ImGui::Dummy(ImVec2(0, 4 * S));
    ImGui::PushFont(fSmall_);
    modalText(info.c_str(), C::dim);
    if (exportFormat_ == kExportLossless)
        modalText("Arquivos sem perdas são grandes (centenas de MB por minuto em Full HD). Abrem no VLC, no "
                  "DaVinci Resolve e em editores baseados no FFmpeg.",
                  C::dim);
    if (outL_.clip || outR_.clip)
        modalText(ICON_FA_TRIANGLE_EXCLAMATION "  O volume atual está fazendo o áudio clipar: o som sairá distorcido.",
                  C::orange);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 8 * S));

    const float bw = 130 * S;
    const bool keys = ImGui::IsWindowFocused();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + w - bw * 2 - 8 * S);
    bool cancel = modalButton("Cancelar", bw, 0) || (keys && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    ImGui::SameLine(0, 8 * S);
    go = modalButton(ICON_FA_FILE_EXPORT "  Exportar...", bw, 1) || go ||
         (keys && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
    if (cancel || go) {
        saveSettings();
        ImGui::CloseCurrentPopup();
    }
    if (go && !cancel) startExport();
    endModal();
}

// Nome de projeto válido como nome de arquivo do Windows.
static std::string cleanProjectName(const char* in) {
    std::string r;
    for (const char* c = in; *c; ++c)
        if (!std::strchr("<>:\"/\\|?*", *c) && (unsigned char)*c >= 32) r += *c;
    size_t a = r.find_first_not_of(' ');
    if (a == std::string::npos) return "";
    r = r.substr(a);
    while (!r.empty() && (r.back() == ' ' || r.back() == '.')) r.pop_back();
    return r;
}

void App::drawNameDialog() {
    static const char* kId = "##novoprojeto";
    bool appearing = false;
    if (nameOpen_) {
        ImGui::OpenPopup(kId);
        nameOpen_ = false;
        appearing = true;
    }
    if (!beginModal(kId, 400.f)) return;
    const float w = ImGui::GetContentRegionAvail().x;
    modalTitle("Novo projeto");
    modalText("Qual é o nome do projeto?", C::dim);
    ImGui::Dummy(ImVec2(0, 2 * S));

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12 * S, 9 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8 * S);
    ImGui::SetNextItemWidth(w);
    if (appearing || nameRefocus_) ImGui::SetKeyboardFocusHere();
    nameRefocus_ = false;
    bool enter = ImGui::InputText("##nome", nameBuf_, sizeof nameBuf_, ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemEdited()) nameErr_.clear();
    ImGui::PopStyleVar(2);
    if (!nameErr_.empty()) {
        ImGui::PushFont(fSmall_);
        modalText(nameErr_.c_str(), C::errText);
        ImGui::PopFont();
    }
    ImGui::Dummy(ImVec2(0, 8 * S));

    const float bw = 130 * S;
    const bool keys = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
    ImGui::SetCursorPosX(ImGui::GetStyle().WindowPadding.x + w - 2 * bw - 8 * S);
    bool cancel = modalButton("Cancelar", bw, 0) || (keys && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    ImGui::SameLine(0, 8 * S);
    bool create = modalButton(ICON_FA_FILE_CIRCLE_PLUS "  Criar", bw, 1) || enter;
    if (cancel) {
        ImGui::CloseCurrentPopup();
    } else if (create) {
        std::string name = cleanProjectName(nameBuf_);
        if (name.empty()) {
            nameErr_ = "Digite um nome para o projeto.";
            nameRefocus_ = true;
        } else {
            ImGui::CloseCurrentPopup();
            doNewProject();
            projectName_ = name;
            projectNamed_ = true;
            toast("Projeto criado: " + name);
        }
    }
    endModal();
}

void App::drawConfirmDialog() {
    static const char* kId = "##confirmar";
    if (confirmOpen_) {
        ImGui::OpenPopup(kId);
        confirmOpen_ = false;
    }
    if (!beginModal(kId, 460.f)) return;
    const float w = ImGui::GetContentRegionAvail().x;
    modalTitle("Salvar alterações?");
    std::string name = path_.empty() ? projectName_ : Media::toUtf8(fs::path(path_).filename().wstring());
    std::string msg = "O projeto \"" + name + "\" tem alterações que não foram salvas. " +
                      (pending_ == PendingAction::Close ? "Deseja salvá-las antes de sair?" : "Deseja salvá-las antes de continuar?");
    modalText(msg.c_str(), C::dim);
    ImGui::Dummy(ImVec2(0, 10 * S));

    const float bw = 124 * S;
    const bool keys = ImGui::IsWindowFocused();
    bool discard = modalButton(ICON_FA_TRASH_CAN "  Não salvar", bw, 3);
    ImGui::SameLine(0, 0);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + w - bw * 3 - 8 * S);
    bool cancel = modalButton("Cancelar", bw, 0) || (keys && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    ImGui::SameLine(0, 8 * S);
    bool save = modalButton(ICON_FA_FLOPPY_DISK "  Salvar", bw, 1) ||
                (keys && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
    if (discard || cancel || save) {
        ImGui::CloseCurrentPopup();
        PendingAction a = pending_;
        pending_ = PendingAction::None;
        if (save) {
            if (saveProject(false)) runAction(a);
        } else if (discard) {
            dirty_ = false;
            runAction(a);
        }
    }
    endModal();
}

bool App::requestClose() {
    if (closeNow_) return true;
    eng_.stop();
    if (exporting_) {  // termina a exportação antes de fechar
        closeAfterExport_ = true;
        toast("O app vai fechar assim que a exportação terminar.");
        return false;
    }
    if (importing_) {
        importCancel_ = true;
        importQueue_.clear();
    }
    requestAction(PendingAction::Close);
    return closeNow_;
}

std::wstring App::windowTitle() const {
    std::wstring name = path_.empty() ? Media::fromUtf8(projectName_) : fs::path(path_).filename().wstring();
    return name + (dirty_ ? L" •" : L"") + L" — Simple Video Editor";
}

// ============================================================================
// Dispositivos / ganho / visão
// ============================================================================
void App::refreshDevices() {
    std::string outName = outIdx_ >= 0 && outIdx_ < (int)eng_.outputs().size() ? eng_.outputs()[outIdx_].name : "";
    const bool wasPlaying = eng_.isPlaying();
    eng_.stop();
    eng_.closeOutput();
    eng_.refreshDevices();
    int no = -1;
    for (int i = 0; i < (int)eng_.outputs().size(); ++i)
        if (eng_.outputs()[i].name == outName) no = i;
    if (no < 0)
        for (int i = 0; i < (int)eng_.outputs().size(); ++i)
            if (eng_.outputs()[i].isDefault) no = i;
    selectOutput(no >= 0 ? no : (eng_.outputs().empty() ? -1 : 0));
    if (wasPlaying) eng_.play(playhead_);
    toast("Lista de dispositivos atualizada.");
}

void App::selectOutput(int index) {
    outputErr_.clear();
    outIdx_ = index;
    if (index < 0) {
        eng_.closeOutput();
        outputErr_ = "Nenhuma saída disponível.";
        return;
    }
    std::string err;
    if (!eng_.openOutput(index, err)) outputErr_ = err;
}

void App::setGainDb(float db) {
    db = std::clamp(db, kGainMinDb, kGainMaxDb);
    if (db != gainDb_) dirty_ = true;
    gainDb_ = db;
    eng_.setGain(gainLinear());
}

float App::gainLinear() const { return dbToLin(gainDb_); }

int64_t App::xToTick(double x) const { return std::max<int64_t>(0, (int64_t)std::llround(viewStart_ + (x - laneL_) * tpp_)); }

void App::zoomAt(float x, double factor) {
    double f = viewStart_ + (x - laneL_) * tpp_;
    tpp_ = std::clamp(tpp_ * factor, 1.0, (double)kSampleRate * 3600.0 * 6.0 / std::max(laneW_, 100.f));
    viewStart_ = std::max(0.0, f - (x - laneL_) * tpp_);
}

void App::zoomFit() {
    int64_t end = std::max<int64_t>(contentEnd(), kSampleRate * 10);
    tpp_ = std::max(1.0, end * 1.04 / std::max(laneW_, 100.f));
    viewStart_ = 0;
}

void App::toast(const std::string& msg, bool error) {
    toastMsg_ = msg;
    toastErr_ = error;
    toastT_ = error ? 5.f : 2.8f;
}

// ============================================================================
// Quadro principal
// ============================================================================
void App::updateMeters(float dt) {
    float ol, orr;
    eng_.takeOutputPeaks(ol, orr);
    outL_.update(ol, dt, 0.9999f);
    outR_.update(orr, dt, 0.9999f);
}

void App::handleShortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    auto pressed = [](ImGuiKey k, bool repeat = false) { return ImGui::IsKeyPressed(k, repeat); };

    if (pressed(ImGuiKey_Escape)) {
        if (importing_) importCancel_ = true;
        else if (exporting_) exportCancel_ = true;
        else {
            hasSel_ = false;
            selClips_.clear();
            syncMode_ = false;
        }
    }
    if (io.KeyCtrl) {
        if (pressed(ImGuiKey_Z)) io.KeyShift ? redo() : undo();
        if (pressed(ImGuiKey_Y)) redo();
        if (pressed(ImGuiKey_S)) saveProject(io.KeyShift);
        if (pressed(ImGuiKey_O)) openProject();
        if (pressed(ImGuiKey_N)) newProject();
        if (pressed(ImGuiKey_E)) exportVideo();
        if (pressed(ImGuiKey_I)) importMedia();
        if (pressed(ImGuiKey_A)) selectAll();
        if (pressed(ImGuiKey_X)) copySelection(true);
        if (pressed(ImGuiKey_C)) copySelection(false);
        if (pressed(ImGuiKey_V)) paste();
        if (pressed(ImGuiKey_Equal) || pressed(ImGuiKey_KeypadAdd)) zoomAt(laneL_ + laneW_ * 0.5f, 0.5);
        if (pressed(ImGuiKey_Minus) || pressed(ImGuiKey_KeypadSubtract)) zoomAt(laneL_ + laneW_ * 0.5f, 2.0);
        if (pressed(ImGuiKey_0)) zoomFit();
        return;
    }
    if (pressed(ImGuiKey_Space)) togglePlay();
    if (pressed(ImGuiKey_S)) splitAtPlayhead();
    if (pressed(ImGuiKey_Delete) || pressed(ImGuiKey_Backspace)) deleteSelection(io.KeyShift);
    if (pressed(ImGuiKey_M)) toggleSync();
    if (pressed(ImGuiKey_Home)) seek(0);
    if (pressed(ImGuiKey_End)) seek(contentEnd());
    if (pressed(ImGuiKey_LeftArrow, true)) io.KeyShift ? seek(playhead_ - kSampleRate) : stepFrames(-1);
    if (pressed(ImGuiKey_RightArrow, true)) io.KeyShift ? seek(playhead_ + kSampleRate) : stepFrames(1);
}

void App::updatePreviewTexture() {
    PreviewFrame nf;
    if (preview_.takeFrame(nf)) {
        std::swap(frame_, nf);
        previewDirty_ = true;
        ++frameGen_;
    }
    const std::shared_ptr<const Lut3D> cube = lutHoverOn_ ? lutHover_ : cube_;  // passar o mouse na lista = prévia
    if (!(shownAdjust_ == adjust_) || shownCube_ != cube) previewDirty_ = true;
    if (!previewDirty_ || frame_.black || frame_.w <= 0) return;
    const uint8_t* src = frame_.rgba.data();
    Img::ColorPipe pipe;
    Img::prepare(adjust_, cube.get(), pipe);
    if (Img::active(pipe)) {
        adjusted_ = frame_.rgba;
        Img::process(adjusted_.data(), (size_t)frame_.w * frame_.h, pipe);
        src = adjusted_.data();
    }
    uploadTexture(previewTex_, src, frame_.w, frame_.h, true);
    shownAdjust_ = adjust_;
    shownCube_ = cube;
    previewDirty_ = false;
}

void App::frame() {
    ImGuiIO& io = ImGui::GetIO();
    const float dt = std::min(io.DeltaTime, 0.1f);
    time_ += dt;
    if (toastT_ > 0.f) toastT_ -= dt;
    if (eng_.isPlaying() && !eng_.outputOpen()) {
        eng_.advanceClock((int64_t)(io.DeltaTime * kSampleRate));
        playhead_ = eng_.position();
    }
    updateMeters(dt);
    handleShortcuts();
    preview_.setTarget(playhead_);
    updatePreviewTexture();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNavInputs);
    ImGui::PopStyleVar();

    const ImVec2 p0 = vp->WorkPos, sz = vp->WorkSize;
    const float tbH = 64 * S, sbH = 30 * S, panelW = 300 * S;
    const float top = p0.y + tbH, bottom = p0.y + sz.y - sbH, x0 = p0.x + panelW, x1 = p0.x + sz.x;
    const float maxTl = std::max(kTimelineMinH * S, (bottom - top) - 160 * S);
    const float tlH = std::clamp(timelineH_ * S, kTimelineMinH * S, maxTl);

    drawToolbar(p0, ImVec2(x1, top));
    drawSidePanel(ImVec2(p0.x, top), ImVec2(x0, bottom));
    drawPreview(ImVec2(x0, top), ImVec2(x1, bottom - tlH));
    drawTimeline(ImVec2(x0, bottom - tlH), ImVec2(x1, bottom));
    drawStatusBar(ImVec2(p0.x, bottom), ImVec2(x1, p0.y + sz.y));
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // sombra do painel lateral sobre a área de edição (à direita dele)
        const ImU32 s0 = IM_COL32(24, 30, 52, 20), s1 = IM_COL32(24, 30, 52, 0);
        dl->AddRectFilledMultiColor(ImVec2(x0, top), ImVec2(x0 + 10 * S, bottom), s0, s1, s1, s0);
        edgeShadow(dl, p0.x, x1, top, 10 * S, 0.10f, true);       // sob a barra superior
        edgeShadow(dl, p0.x, x1, bottom, 6 * S, 0.05f, false);    // sobre a barra de status
    }
    drawExportDialog();
    drawConfirmDialog();
    drawNameDialog();
    drawOverlays();

    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(1, 1));
    ImGui::End();
}

// ============================================================================
// Widgets
// ============================================================================
// style: 0 = neutro, 1 = transporte (circular)
bool App::iconButton(const char* id, const char* icon, ImVec2 pos, ImVec2 size, const char* tip, int style, bool enabled,
                     bool active) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##b", size) && enabled;
    bool hov = ImGui::IsItemHovered() && enabled, held = ImGui::IsItemActive() && enabled;
    ImGui::PopID();
    ImVec2 b(pos.x + size.x, pos.y + size.y);
    float round = style == 0 ? 7.f * S : size.y * 0.5f;
    ImU32 bgc, fg = enabled ? C::text : C::faint;
    if (style == 1) {
        bgc = active ? C::accent : held ? C::accent : hov ? C::hover : C::panel3;
        if (active && hov) bgc = C::accentHi;
        fg = active || held ? C::white : fg;
    } else {
        bgc = held ? C::hover : hov ? C::panel3 : 0;
        if (active) bgc = withAlpha(C::accent, 0.25f);
    }
    if (bgc) dl->AddRectFilled(pos, b, bgc, round);
    ImFont* f = style == 0 ? fIcon_ : fIconLg_;
    // ícone de um só caractere: centraliza pelo desenho real do glyph (não pela caixa da fonte)
    unsigned int cp = 0;
    const char* end = icon + ImTextCharFromUtf8(&cp, icon, nullptr);
    const ImFontGlyph* g = *end == 0 ? f->FindGlyphNoFallback((ImWchar)cp) : nullptr;
    if (g) {
        float gx = (pos.x + b.x) * 0.5f - (g->X0 + g->X1) * 0.5f, gy = (pos.y + b.y) * 0.5f - (g->Y0 + g->Y1) * 0.5f;
        if (cp == 0xf04b) gx += (g->X1 - g->X0) * 0.10f;  // "play": centro visual do triângulo fica à direita
        dl->AddText(f, f->FontSize, ImVec2(std::round(gx), std::round(gy)), fg, icon);
    } else {
        textCentered(dl, f, pos, b, fg, icon);
    }
    if (tip && ImGui::IsItemHovered()) ImGui::SetItemTooltip("%s", tip);
    return clicked;
}

// Controle deslizante dos ajustes de vídeo: zero no meio, preenchimento do zero até o valor.
bool App::adjustSlider(const char* id, const char* label, float& v, float lo, float hi, float step, const char* fmt,
                       float width, ImU32 grad0, ImU32 grad1) {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = 40 * S, trackY = p.y + 29 * S, knobR = 7.5f * S;
    const float tx0 = p.x + knobR, tx1 = p.x + width - knobR;
    const float old = v;

    ImGui::PushID(id);
    ImGui::InvisibleButton("##s", ImVec2(width, h));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    auto valAt = [&](float mx) { return lo + std::clamp((mx - tx0) / (tx1 - tx0), 0.f, 1.f) * (hi - lo); };
    if (ImGui::IsItemActivated() && !(io.KeyCtrl || io.KeyShift)) v = valAt(io.MousePos.x);
    else if (act && io.MouseDelta.x != 0.f) {
        if (io.KeyCtrl || io.KeyShift) v += io.MouseDelta.x / (tx1 - tx0) * (hi - lo) * 0.15f;  // ajuste fino
        else v = valAt(io.MousePos.x);
    }
    if (hov && ImGui::IsMouseDoubleClicked(0)) v = 0.f;
    if (hov && io.MouseWheel != 0.f && !sideScrollable_) v += io.MouseWheel * step;  // painel rolável: a roda rola
    v = std::clamp(v, lo, hi);
    if (std::fabs(v) < step * 0.25f) v = 0.f;
    if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (hov && !act) ImGui::SetItemTooltip("Arraste para ajustar\nCtrl+arrastar: ajuste fino\nRoda do mouse: passo a passo\nDuplo clique: zera");
    ImGui::PopID();

    // rótulo e valor
    text(dl, fUI_, ImVec2(p.x, p.y + 2 * S), C::text, label);
    char vb[32];
    snprintf(vb, sizeof vb, fmt, v);
    for (char* c = vb; *c; ++c)
        if (*c == '.') *c = ',';
    if (v == 0.f) snprintf(vb, sizeof vb, "0");
    const ImVec2 vs = textSize(fSmall_, vb);
    const ImVec2 pa(p.x + width - vs.x - 14 * S, p.y), pb(p.x + width, p.y + 20 * S);
    dl->AddRectFilled(pa, pb, v != 0.f ? withAlpha(C::accent, 0.14f) : C::panel3, 5 * S);
    textCentered(dl, fSmall_, pa, pb, v != 0.f ? C::accent : C::dim, vb);

    // trilho
    const float zx = tx0 + (0.f - lo) / (hi - lo) * (tx1 - tx0), vx = tx0 + (v - lo) / (hi - lo) * (tx1 - tx0);
    dl->AddRectFilled(ImVec2(tx0 - 2 * S, trackY - 2.5f * S), ImVec2(tx1 + 2 * S, trackY + 2.5f * S), C::well, 3 * S);
    if (grad0) {  // trilho colorido (ex.: azul -> amarelo), mais forte nas pontas
        const ImVec2 ga(tx0 - 1 * S, trackY - 2 * S), gb(tx1 + 1 * S, trackY + 2 * S);
        const float mx = (ga.x + gb.x) * 0.5f;
        const ImU32 c0 = withAlpha(grad0, 0.85f), c1 = withAlpha(grad1, 0.85f), mid = C::well;
        dl->AddRectFilledMultiColor(ga, ImVec2(mx, gb.y), c0, mid, mid, c0);
        dl->AddRectFilledMultiColor(ImVec2(mx, ga.y), gb, mid, c1, c1, mid);
    }
    dl->AddRect(ImVec2(tx0 - 2 * S, trackY - 2.5f * S), ImVec2(tx1 + 2 * S, trackY + 2.5f * S), C::border, 3 * S);
    if (v != 0.f && !grad0)
        dl->AddRectFilled(ImVec2(std::min(zx, vx), trackY - 2.5f * S), ImVec2(std::max(zx, vx), trackY + 2.5f * S),
                          withAlpha(C::accent, 0.8f), 2 * S);
    dl->AddLine(ImVec2(zx, trackY - 6 * S), ImVec2(zx, trackY + 6 * S), C::faint, 1.f * S);
    // botão
    const ImVec2 kc(vx, trackY);
    dl->AddCircleFilled(ImVec2(kc.x, kc.y + 1.5f * S), knobR, C::knobShadow, 24);
    dl->AddCircleFilled(kc, knobR, C::knobTop, 24);
    dl->AddCircle(kc, knobR, act || hov ? C::accentHi : C::knobBorder, 24, 1.3f * S);
    if (act) dl->AddCircleFilled(kc, 2.5f * S, C::accent, 12);

    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
    return v != old;
}

// Caixa de seleção de dispositivo no visual do app: ícone, nome e seta discreta; lista com ✓ no item atual.
bool App::deviceCombo(const char* id, const char* icon, const std::vector<AudioDevice>& devs, int current, float width,
                      int& chosen) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = 40 * S, r = 10 * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), e(p.x + width, p.y + h);
    ImGui::PushID(id);
    const bool clicked = ImGui::InvisibleButton("##field", ImVec2(width, h));
    const bool hov = ImGui::IsItemHovered();
    const bool open = ImGui::IsPopupOpen("##list");
    if (clicked) ImGui::OpenPopup("##list");
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    dl->AddRectFilled(p, e, open ? C::panel : hov ? C::panel3 : C::panel2, r);
    dl->AddRect(p, e, open ? C::accent : hov ? C::faint : C::border, r, 0, open ? 1.5f * S : 1.f * S);
    const float isz = 26 * S;
    const ImVec2 ia(p.x + 7 * S, p.y + (h - isz) * 0.5f), ib(ia.x + isz, ia.y + isz);
    textCentered(dl, fIcon_, ia, ib, C::accent, icon);
    const char* name = current >= 0 && current < (int)devs.size() ? devs[current].name.c_str() : "Nenhum dispositivo";
    const float tx = ib.x + 10 * S, chevX = e.x - 26 * S;
    dl->PushClipRect(ImVec2(tx, p.y), ImVec2(chevX - 6 * S, e.y), true);
    text(dl, fUI_, ImVec2(tx, p.y + (h - fUI_->FontSize) * 0.5f), C::text, name);
    dl->PopClipRect();
    textCentered(dl, fSmall_, ImVec2(chevX, p.y), ImVec2(e.x - 8 * S, e.y), open ? C::accent : C::dim,
                 open ? ICON_FA_CHEVRON_UP : ICON_FA_CHEVRON_DOWN);
    if (hov && textSize(fUI_, name).x > chevX - 6 * S - tx) ImGui::SetItemTooltip("%s", name);

    bool changed = false;
    ImGui::SetNextWindowPos(ImVec2(p.x, e.y + 6 * S));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(std::max(width, 380 * S), 420 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6 * S, 6 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 12 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2 * S));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0, 0, 0, 0));
    if (ImGui::BeginPopup("##list", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImDrawList* pl = ImGui::GetWindowDrawList();
        const ImVec2 wa = ImGui::GetWindowPos(), wb(wa.x + ImGui::GetWindowWidth(), wa.y + ImGui::GetWindowHeight());
        pl->PushClipRectFullScreen();
        softShadow(pl, wa, wb, 12 * S, 14 * S, 0.12f, 5 * S);
        pl->AddRectFilled(wa, wb, C::panel, 12 * S);
        pl->AddRect(wa, wb, C::border, 12 * S);
        pl->PopClipRect();
        const float rowH = 34 * S;
        float rowW = std::max(width - 12 * S, 0.f);
        for (const auto& d : devs)
            rowW = std::max(rowW, std::min(40 * S + textSize(fUI_, d.name.c_str()).x + (d.isDefault ? 70 * S : 0.f) + 16 * S,
                                           368 * S));
        for (int i = 0; i < (int)devs.size(); ++i) {
            ImGui::PushID(i);
            const ImVec2 ra = ImGui::GetCursorScreenPos();
            const float w = rowW;
            if (ImGui::InvisibleButton("##row", ImVec2(w, rowH))) {
                chosen = i;
                changed = i != current;
                ImGui::CloseCurrentPopup();
            }
            const bool rh = ImGui::IsItemHovered(), sel = i == current;
            const ImVec2 rb(ra.x + w, ra.y + rowH);
            if (sel) pl->AddRectFilled(ra, rb, withAlpha(C::accent, 0.10f), 8 * S);
            else if (rh) pl->AddRectFilled(ra, rb, C::panel3, 8 * S);
            if (sel) textCentered(pl, fSmall_, ImVec2(ra.x + 4 * S, ra.y), ImVec2(ra.x + 30 * S, rb.y), C::accent, ICON_FA_CHECK);
            const float nx = ra.x + 32 * S, ny = ra.y + (rowH - fUI_->FontSize) * 0.5f;
            pl->PushClipRect(ImVec2(nx, ra.y), ImVec2(rb.x - 8 * S, rb.y), true);
            text(pl, fUI_, ImVec2(nx, ny), sel ? C::accent : C::text, devs[i].name.c_str());
            if (devs[i].isDefault) {
                const float tw = textSize(fUI_, devs[i].name.c_str()).x;
                const char* tag = "PADRÃO";
                const ImVec2 ts = textSize(fSmall_, tag);
                const ImVec2 ta(nx + tw + 10 * S, ra.y + (rowH - ts.y) * 0.5f - 2 * S);
                pl->AddRectFilled(ta, ImVec2(ta.x + ts.x + 12 * S, ta.y + ts.y + 4 * S), C::panel3, 5 * S);
                text(pl, fSmall_, ImVec2(ta.x + 6 * S, ta.y + 2 * S), C::dim, tag);
            }
            pl->PopClipRect();
            ImGui::PopID();
        }
        if (devs.empty()) {
            ImGui::Dummy(ImVec2(rowW, 4 * S));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 10 * S);
            ImGui::TextDisabled("Nenhum dispositivo encontrado");
            ImGui::Dummy(ImVec2(rowW, 4 * S));
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
    ImGui::PopID();
    return changed;
}

void App::drawMeter(ImVec2 p, ImVec2 size, const MeterState& m) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 b(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, b, C::well, 3.f * S);
    auto yOf = [&](float db) { return b.y - std::clamp((db + 60.f) / 60.f, 0.f, 1.f) * size.y; };
    float ly = yOf(m.level);
    struct Zone {
        float lo, hi;
        ImU32 c;
    } zones[] = {{-60.f, -12.f, C::green}, {-12.f, -3.f, C::yellow}, {-3.f, 0.f, C::rec}};
    for (auto& z : zones) {
        float y0 = yOf(z.hi), y1 = yOf(z.lo);
        dl->AddRectFilled(ImVec2(p.x, y0), ImVec2(b.x, y1), withAlpha(z.c, 0.10f));
        float topY = std::max(ly, y0);
        if (topY < y1) dl->AddRectFilled(ImVec2(p.x, topY), ImVec2(b.x, y1), z.c);
    }
    for (float y = b.y - 3.f * S; y > p.y; y -= 3.f * S)
        dl->AddLine(ImVec2(p.x, y), ImVec2(b.x, y), withAlpha(C::well, 0.63f), 1.f);
    if (m.hold > -59.f) {
        float hy = yOf(m.hold);
        ImU32 hc = m.hold > -3.f ? C::rec : m.hold > -12.f ? C::yellow : C::green;
        dl->AddRectFilled(ImVec2(p.x, hy - 1.f * S), ImVec2(b.x, hy + 1.f * S), hc);
    }
}

bool App::clipLed(const char* id, ImVec2 p, ImVec2 size, const MeterState& a, const MeterState& b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(p);
    bool clicked = ImGui::InvisibleButton(id, size);
    ImVec2 e(p.x + size.x, p.y + size.y);
    bool clip = a.clip || b.clip;
    bool nearClip = !clip && (a.hold > -3.f || b.hold > -3.f);
    ImU32 c = clip ? C::rec : nearClip ? C::orange : C::ledOff;
    if (clip || nearClip)
        dl->AddRectFilled(ImVec2(p.x - 2 * S, p.y - 2 * S), ImVec2(e.x + 2 * S, e.y + 2 * S), withAlpha(c, 0.25f), 5.f * S);
    dl->AddRectFilled(p, e, c, 3.f * S);
    textCentered(dl, fSmall_, p, e, clip || nearClip ? C::white : C::ledOffText, "CLIP");
    if (ImGui::IsItemHovered())
        ImGui::SetItemTooltip(clip ? "Clipou! O som passou de 0 dBFS. Clique para limpar."
                                   : nearClip ? "Perto de clipar (acima de -3 dBFS)." : "Indicador de clipagem. Clique para limpar.");
    return clicked;
}

void App::drawFader(ImVec2 p, ImVec2 size) {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float knobH = 30 * S, knobW = size.x;
    const float top = p.y + knobH * 0.5f, bot = p.y + size.y - knobH * 0.5f, travel = bot - top;
    const float cx = p.x + size.x * 0.5f;

    ImGui::SetCursorScreenPos(p);
    ImGui::InvisibleButton("##fader", size);
    faderA_ = p;
    faderB_ = ImVec2(p.x + size.x, p.y + size.y);
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    float pos = faderDbToPos(gainDb_);
    float ky = bot - pos * travel;

    if (ImGui::IsItemActivated() && std::fabs(io.MousePos.y - ky) > knobH * 0.5f) {
        setGainDb(faderPosToDb((bot - io.MousePos.y) / travel));  // clique no trilho: salta para lá
    } else if (act && io.MouseDelta.y != 0.f) {
        float k = (io.KeyCtrl || io.KeyShift) ? 0.15f : 1.f;  // Ctrl/Shift = ajuste fino
        setGainDb(faderPosToDb(pos - io.MouseDelta.y / travel * k));
    }
    if (hov && ImGui::IsMouseDoubleClicked(0)) setGainDb(0.f);
    if (hov && io.MouseWheel != 0.f) {
        float base = gainDb_ <= kGainMinDb + 0.1f ? -60.5f : gainDb_;
        setGainDb(std::round((base + io.MouseWheel * (io.KeyShift ? 0.1f : 0.5f)) * 10.f) / 10.f);
    }
    if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (hov && !act)
        ImGui::SetItemTooltip("Arraste para ajustar o volume do áudio\nCtrl+arrastar: ajuste fino\nRoda do mouse: ±0,5 dB\nDuplo clique: 0 dB");

    pos = faderDbToPos(gainDb_);
    ky = bot - pos * travel;
    dl->AddRectFilled(ImVec2(cx - 3 * S, top), ImVec2(cx + 3 * S, bot), C::well, 3 * S);
    ImU32 fillC = gainDb_ > 0.05f ? C::orange : C::accent;
    dl->AddRectFilled(ImVec2(cx - 3 * S, ky), ImVec2(cx + 3 * S, bot), withAlpha(fillC, 0.75f), 3 * S);
    const float ticks[] = {0, 24, 12, 6, -6, -12, -24, -40, kGainMinDb};  // 0 dB primeiro: tem prioridade
    std::vector<float> used;  // posições já rotuladas (rótulos não se sobrepõem quando o fader é baixo)
    for (float t : ticks) {
        float y = bot - faderDbToPos(t) * travel;
        bool crowded = false;
        for (float u : used) crowded |= std::fabs(u - y) < fSmall_->FontSize + 1 * S;
        if (crowded) continue;
        used.push_back(y);
        float w = t == 0.f ? 12 * S : 7 * S;
        dl->AddLine(ImVec2(cx - 6 * S - w, y), ImVec2(cx - 6 * S, y), t == 0.f ? C::dim : C::faint, 1.f);
        dl->AddLine(ImVec2(cx + 6 * S, y), ImVec2(cx + 6 * S + w, y), t == 0.f ? C::dim : C::faint, 1.f);
        char lbl[8];
        if (t <= kGainMinDb) snprintf(lbl, sizeof lbl, "-\xE2\x88\x9E");
        else snprintf(lbl, sizeof lbl, t > 0 ? "+%d" : "%d", (int)t);
        ImVec2 ts = textSize(fSmall_, lbl);
        text(dl, fSmall_, ImVec2(p.x - ts.x - 6 * S, y - ts.y * 0.5f), t == 0.f ? C::text : C::dim, lbl);
    }
    ImVec2 ka(p.x, ky - knobH * 0.5f), kb(p.x + knobW, ky + knobH * 0.5f);
    dl->AddRectFilled(ImVec2(ka.x, ka.y + 3 * S), ImVec2(kb.x, kb.y + 3 * S), C::knobShadow, 6 * S);
    dl->AddRectFilledMultiColor(ka, kb, C::knobTop, C::knobTop, C::knobBot, C::knobBot);
    dl->AddRect(ka, kb, act || hov ? C::accentHi : C::knobBorder, 4 * S, 0, 1.2f * S);
    for (int i = -1; i <= 1; ++i) {
        float y = ky + i * 5 * S;
        dl->AddLine(ImVec2(ka.x + 7 * S, y), ImVec2(kb.x - 7 * S, y), i == 0 ? C::knobCenter : C::knobGroove,
                    i == 0 ? 2.f * S : 1.f * S);
    }
}

// ============================================================================
// Barra superior
// ============================================================================
void App::drawToolbar(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, C::panel);
    const float cy = (a.y + b.y) * 0.5f;
    const ImVec2 bs(34 * S, 34 * S);
    float x = a.x + 18 * S;
    const bool idle = !busy();
    auto sep = [&] {
        x += 10 * S;
        dl->AddLine(ImVec2(x, cy - 14 * S), ImVec2(x, cy + 14 * S), C::border);
        x += 14 * S;
    };
    auto btn = [&](const char* id, const char* icon, const char* tip, bool enabled) {
        bool r = iconButton(id, icon, ImVec2(x, cy - bs.y / 2), bs, tip, 0, enabled);
        x += bs.x + 4 * S;
        return r;
    };

    if (btn("new", ICON_FA_FILE_CIRCLE_PLUS, "Novo projeto (Ctrl+N)", idle)) newProject();
    if (btn("open", ICON_FA_FOLDER_OPEN, "Abrir projeto (Ctrl+O)", idle)) openProject();
    if (btn("save", ICON_FA_FLOPPY_DISK, "Salvar projeto (Ctrl+S)\nCtrl+Shift+S: salvar como", idle))
        saveProject(ImGui::GetIO().KeyShift);
    if (btn("import", ICON_FA_FILE_IMPORT, "Importar vídeos e áudios (Ctrl+I)\nTambém dá para arrastar arquivos para a janela",
            !exporting_))
        importMedia();
    if (btn("export", ICON_FA_FILE_EXPORT, "Exportar MP4 / sem perdas (Ctrl+E)", idle && !video_.empty())) exportVideo();
    sep();
    if (btn("undo", ICON_FA_ROTATE_LEFT, "Desfazer (Ctrl+Z)", idle && !undo_.empty())) undo();
    if (btn("redo", ICON_FA_ROTATE_RIGHT, "Refazer (Ctrl+Y)", idle && !redo_.empty())) redo();
    sep();
    if (btn("split", ICON_FA_SCISSORS, "Dividir os clipes no cursor (S)", idle && contentEnd() > 0)) splitAtPlayhead();
    if (btn("delete", ICON_FA_TRASH_CAN, "Apagar a seleção (Delete)\nShift+Delete: apaga e fecha o buraco",
            idle && (hasSel_ || !selClips_.empty())))
        deleteSelection(ImGui::GetIO().KeyShift);
    if (btn("sync", ICON_FA_ARROWS_LEFT_RIGHT,
            "Mover tudo (M)\nSeleciona vídeo e áudio juntos para arrastar sem perder a sincronia,\n"
            "inclusive para antes do 0 (o que fica antes do 0 não aparece, mas não é apagado)",
            (idle && contentEnd() > 0) || syncMode_))
        toggleSync();
    if (syncMode_) {  // botão ligado: fundo de destaque
        const ImVec2 pa(x - bs.x - 4 * S, cy - bs.y / 2);
        ImGui::GetWindowDrawList()->AddRect(pa, ImVec2(pa.x + bs.x, pa.y + bs.y), C::accent, 7 * S, 0, 2 * S);
    }
    sep();
    if (btn("refresh", ICON_FA_ARROWS_ROTATE, "Atualizar dispositivos de áudio\n(use depois de conectar ou trocar a saída)", true))
        refreshDevices();

    // transporte + cronômetro, centralizados
    const float tw = 40 * S, bigW = 46 * S;
    const std::string tbuf = fmtTime(playhead_), dur = "/ " + fmtTime(contentEnd(), false);
    const float durW = textSize(fSmall_, dur.c_str()).x;
    const float timeW = std::max(monoWidth(fBig_, tbuf.c_str()), monoWidth(fBig_, "00:00.000")) + durW + 46 * S;
    const float groupW = tw + 8 * S + bigW + 8 * S + tw + 16 * S + timeW;
    float gx = std::max(x + 40 * S, (a.x + b.x) * 0.5f - groupW * 0.5f);
    if (iconButton("home", ICON_FA_BACKWARD_STEP, ImVec2(gx, cy - tw / 2), ImVec2(tw, tw), "Voltar ao início (Home)", 1)) seek(0);
    gx += tw + 8 * S;
    const bool playing = eng_.isPlaying();
    if (iconButton("play", playing ? ICON_FA_PAUSE : ICON_FA_PLAY, ImVec2(gx, cy - bigW / 2), ImVec2(bigW, bigW),
                   playing ? "Pausar (Espaço)" : "Tocar (Espaço)", 1, true, playing))
        togglePlay();
    gx += bigW + 8 * S;
    if (iconButton("end", ICON_FA_FORWARD_STEP, ImVec2(gx, cy - tw / 2), ImVec2(tw, tw), "Ir para o fim (End)", 1))
        seek(contentEnd());
    gx += tw + 16 * S;

    ImVec2 ta(gx, cy - 22 * S), tb(gx + timeW, cy + 22 * S);
    dl->AddRectFilled(ta, tb, C::well, 10 * S);
    dl->PushClipRect(ta, tb, true);
    edgeShadow(dl, ta.x, tb.x, ta.y, 5 * S, 0.06f, true);
    dl->PopClipRect();
    dl->AddRect(ta, tb, playing ? withAlpha(C::accent, 0.6f) : C::border, 10 * S);
    monoText(dl, fBig_, ImVec2(ta.x + 18 * S, cy - fBig_->FontSize * 0.5f), C::text, tbuf.c_str());
    text(dl, fSmall_, ImVec2(tb.x - 16 * S - durW, cy - fSmall_->FontSize * 0.5f + 4 * S), C::dim, dur.c_str());

    float rx = b.x - 18 * S - bs.x;
    if (iconButton("fit", ICON_FA_EXPAND, ImVec2(rx, cy - bs.y / 2), bs, "Ajustar à tela (Ctrl+0)", 0)) zoomFit();
    rx -= bs.x + 4 * S;
    if (iconButton("zin", ICON_FA_MAGNIFYING_GLASS_PLUS, ImVec2(rx, cy - bs.y / 2), bs, "Aproximar (Ctrl + roda, Ctrl+=)", 0))
        zoomAt(laneL_ + laneW_ * 0.5f, 0.5);
    rx -= bs.x + 4 * S;
    if (iconButton("zout", ICON_FA_MAGNIFYING_GLASS_MINUS, ImVec2(rx, cy - bs.y / 2), bs, "Afastar (Ctrl + roda, Ctrl+-)", 0))
        zoomAt(laneL_ + laneW_ * 0.5f, 2.0);
}

// ============================================================================
// Painel lateral: ajustes do vídeo e volume do áudio
// ============================================================================
void App::drawVideoControls(ImVec2 a, float w, float& y) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float x = a.x;
    const bool hasVideo = projW_ > 0;

    // orientação + botões de girar
    const bool swap = rotation_ == 90 || rotation_ == 270;
    const int ow = swap ? projH_ : projW_, oh = swap ? projW_ : projH_;
    const float cardH = 46 * S;
    const ImVec2 ca(x, y), cb(x + w, y + cardH);
    dl->AddRectFilled(ca, cb, C::panel2, 10 * S);
    dl->AddRect(ca, cb, C::border, 10 * S);
    // desenho da proporção (um retângulo que gira junto)
    {
        const ImVec2 c(ca.x + 26 * S, (ca.y + cb.y) * 0.5f);
        float rw = 24 * S, rh = 16 * S;
        if (hasVideo) {
            const float k = std::min(26 * S / ow, 26 * S / oh);
            rw = std::max(8 * S, ow * k);
            rh = std::max(8 * S, oh * k);
        }
        dl->AddRectFilled(ImVec2(c.x - rw / 2, c.y - rh / 2), ImVec2(c.x + rw / 2, c.y + rh / 2),
                          withAlpha(C::accent, hasVideo ? 0.14f : 0.06f), 3 * S);
        dl->AddRect(ImVec2(c.x - rw / 2, c.y - rh / 2), ImVec2(c.x + rw / 2, c.y + rh / 2),
                    hasVideo ? C::accent : C::faint, 3 * S, 0, 1.5f * S);
    }
    text(dl, fBold_, ImVec2(ca.x + 50 * S, ca.y + 6 * S), hasVideo ? C::text : C::dim, orientationName(ow, oh));
    char res[64];
    if (hasVideo) snprintf(res, sizeof res, "%d \xC3\x97 %d%s", ow, oh, rotation_ ? "  \xE2\x80\xA2  girado" : "");
    else snprintf(res, sizeof res, "Importe um vídeo");
    text(dl, fSmall_, ImVec2(ca.x + 50 * S, ca.y + 26 * S), C::dim, res);
    const ImVec2 bs(32 * S, 32 * S);
    if (iconButton("rotl", ICON_FA_ROTATE_LEFT, ImVec2(cb.x - 2 * bs.x - 14 * S, ca.y + (cardH - bs.y) / 2), bs,
                   "Girar 90° para a esquerda", 0, hasVideo && !busy()))
        rotate(-90);
    if (iconButton("rotr", ICON_FA_ROTATE_RIGHT, ImVec2(cb.x - bs.x - 10 * S, ca.y + (cardH - bs.y) / 2), bs,
                   "Girar 90° para a direita", 0, hasVideo && !busy()))
        rotate(90);
    y += cardH + 12 * S;

    // ajustes de cor
    ImGui::BeginDisabled(!hasVideo || busy());
    bool changed = false;
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    changed |= adjustSlider("exp", ICON_FA_SUN "  Exposição", adjust_.exposure, -2.f, 2.f, 0.05f, "%+.2f EV", w);
    changed |= adjustSlider("con", ICON_FA_CIRCLE_HALF_STROKE "  Contraste", adjust_.contrast, -100.f, 100.f, 1.f, "%+.0f", w);
    changed |= adjustSlider("sha", ICON_FA_MOON "  Sombras", adjust_.shadows, -100.f, 100.f, 1.f, "%+.0f", w);
    changed |= adjustSlider("hig", ICON_FA_SUN "  Realces", adjust_.highlights, -100.f, 100.f, 1.f, "%+.0f", w);
    changed |= adjustSlider("sat", ICON_FA_DROPLET "  Saturação", adjust_.saturation, -100.f, 100.f, 1.f, "%+.0f", w);
    changed |= adjustSlider("tmp", ICON_FA_TEMPERATURE_HALF "  Temperatura", adjust_.temperature, -100.f, 100.f, 1.f, "%+.0f",
                            w, C::tempCold, C::tempWarm);
    changed |= adjustSlider("tnt", ICON_FA_PALETTE "  Matiz", adjust_.tint, -100.f, 100.f, 1.f, "%+.0f", w, C::tintGreen,
                            C::tintMagenta);
    if (changed) dirty_ = true;
    y = ImGui::GetCursorScreenPos().y + 4 * S;

    ImGui::EndDisabled();

    // restaurar
    const char* rl = ICON_FA_ARROW_ROTATE_LEFT "  Restaurar ajustes";
    const ImVec2 rs = textSize(fSmall_, rl);
    const ImVec2 ra(x + w - rs.x - 16 * S, y - 2 * S), rb(x + w, y + 20 * S);
    const bool canReset = !adjust_.neutral() && !busy();
    ImGui::SetCursorScreenPos(ra);
    if (ImGui::InvisibleButton("##reset", ImVec2(rb.x - ra.x, rb.y - ra.y)) && canReset) {
        adjust_ = VideoAdjust{};
        dirty_ = true;
    }
    const bool rh = ImGui::IsItemHovered() && canReset;
    if (rh) dl->AddRectFilled(ra, rb, C::panel3, 6 * S);
    textCentered(dl, fSmall_, ra, rb, canReset ? (rh ? C::accent : C::dim) : C::faint, rl);
    y += 26 * S;
    drawLutList(x, w, y, hasVideo && !busy());
}

void App::drawSidePanel(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    lutHoverOn_ = false;  // refeito a cada quadro pela lista de LUTs
    lutHover_.reset();
    dl->AddRectFilled(a, b, C::panel);
    const float pad = 18 * S, w = (b.x - a.x) - pad * 2;
    const float x = a.x + pad;

    // abas: Vídeo | Áudio (controle segmentado, fixo no topo)
    {
        const float tabH = 36 * S;
        const ImVec2 ta(x, a.y + 14 * S), tb(x + w, a.y + 14 * S + tabH);
        dl->AddRectFilled(ta, tb, C::well, 10 * S);
        dl->AddRect(ta, tb, C::border, 10 * S);
        const char* names[2] = {ICON_FA_FILM "   Vídeo", ICON_FA_VOLUME_HIGH "   Áudio"};
        const float hw = (w - 6 * S) * 0.5f;
        for (int i = 0; i < 2; ++i) {
            const ImVec2 pa(ta.x + 3 * S + i * hw, ta.y + 3 * S), pb(pa.x + hw, tb.y - 3 * S);
            ImGui::SetCursorScreenPos(pa);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##tab", ImVec2(pb.x - pa.x, pb.y - pa.y)) && sideTab_ != i) {
                sideTab_ = i;
                sideScroll_ = sideScrollTarget_ = 0.f;
                saveSettings();
            }
            const bool hov = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool sel = sideTab_ == i;
            if (sel) {
                softShadow(dl, pa, pb, 8 * S, 3 * S, 0.10f, 1 * S);
                dl->AddRectFilled(pa, pb, C::panel, 8 * S);
            } else if (hov) {
                dl->AddRectFilled(pa, pb, C::panel3, 8 * S);
            }
            textCentered(dl, fBold_, pa, pb, sel ? C::accent : hov ? C::text : C::dim, names[i]);
        }
        a.y = tb.y + 6 * S;  // o conteúdo da aba começa abaixo das abas
        dl->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, a.y), C::border);
    }

    // conteúdo mais alto que a janela: o painel rola (roda do mouse em qualquer ponto, suave, barra arrastável)
    static float contentH = 0.f;
    ImGuiIO& io = ImGui::GetIO();
    const float viewH = b.y - a.y;
    const float maxScroll = std::max(0.f, contentH - viewH);
    sideScrollable_ = maxScroll > 0.f;
    const ImVec2 m = io.MousePos;
    if (sideTab_ != 1) faderA_ = faderB_ = ImVec2(0, 0);  // o fader só existe na aba de áudio
    const bool overFader = m.x >= faderA_.x && m.x <= faderB_.x && m.y >= faderA_.y && m.y <= faderB_.y;
    if (ImGui::IsMouseHoveringRect(a, b) && io.MouseWheel != 0.f && sideScrollable_ && !overFader &&
        !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
        sideScrollTarget_ -= io.MouseWheel * 90 * S;
    // barra de rolagem (arrastável)
    const float sbW = 8 * S, thH = sideScrollable_ ? std::max(36 * S, viewH * viewH / std::max(contentH, 1.f)) : viewH;
    bool sbHot = false;
    if (sideScrollable_) {
        ImGui::SetCursorScreenPos(ImVec2(b.x - sbW - 2 * S, a.y));
        ImGui::InvisibleButton("##sidescroll", ImVec2(sbW + 2 * S, viewH));
        static float grabOff = 0.f;
        const float ty = a.y + (viewH - thH) * (sideScroll_ / maxScroll);
        if (ImGui::IsItemActivated()) grabOff = (m.y >= ty && m.y <= ty + thH) ? m.y - ty : thH * 0.5f;
        if (ImGui::IsItemActive()) {
            sideScrollTarget_ = (m.y - grabOff - a.y) / std::max(1.f, viewH - thH) * maxScroll;
            sideScroll_ = std::clamp(sideScrollTarget_, 0.f, maxScroll);  // arrastando: sem atraso
        }
        sbHot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    }
    sideScrollTarget_ = std::clamp(sideScrollTarget_, 0.f, maxScroll);
    sideScroll_ += (sideScrollTarget_ - sideScroll_) * std::min(1.f, io.DeltaTime * 16.f);
    if (std::fabs(sideScrollTarget_ - sideScroll_) < 0.5f) sideScroll_ = sideScrollTarget_;
    auto drawScrollbar = [&] {
        if (!sideScrollable_) return;
        const float ty = a.y + (viewH - thH) * (sideScroll_ / maxScroll);
        const float bx = sbHot ? b.x - sbW : b.x - 6 * S;
        dl->AddRectFilled(ImVec2(bx, ty + 3 * S), ImVec2(b.x - 2 * S, ty + thH - 3 * S), sbHot ? C::faint : C::hover, 3 * S);
    };
    // recorte também para o mouse: controles rolados para fora da área não recebem cliques
    ImGui::PushClipRect(a, ImVec2(b.x - (sideScrollable_ ? sbW + 2 * S : 0.f), b.y), true);
    const float y0 = a.y + 18 * S - sideScroll_;
    float y = y0;
    auto label = [&](const char* s) {
        text(dl, fSmall_, ImVec2(x + 2 * S, y), C::dim, s);
        y += 20 * S;
    };

    if (sideTab_ == 0) {
        label("ORIENTAÇÃO E COR");
        drawVideoControls(ImVec2(x, y), w, y);
        contentH = (y + 14 * S) - (y0 - 18 * S);
        ImGui::PopClipRect();
        drawScrollbar();
        return;
    }

    label("SAÍDA (MONITOR)");
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    int chosen = -1;
    if (deviceCombo("##output", ICON_FA_HEADPHONES, eng_.outputs(), outIdx_, w, chosen)) selectOutput(chosen);
    y += 40 * S + 4 * S;
    if (!outputErr_.empty()) {
        std::string t = std::string(ICON_FA_TRIANGLE_EXCLAMATION) + " " + outputErr_;
        dl->PushClipRect(ImVec2(x, y), ImVec2(x + w, y + 18 * S), true);
        text(dl, fSmall_, ImVec2(x, y + 2 * S), C::orange, t.c_str());
        dl->PopClipRect();
        if (ImGui::IsMouseHoveringRect(ImVec2(x, y), ImVec2(x + w, y + 18 * S))) ImGui::SetTooltip("%s", outputErr_.c_str());
        y += 20 * S;
    }
    y += 12 * S;
    label("VOLUME GERAL");
    y += 4 * S;
    const float mixH = std::max(300 * S, b.y - 14 * S - y);
    drawMixer(ImVec2(a.x, y), ImVec2(b.x, y + mixH));
    contentH = (y + mixH + 14 * S) - (y0 - 18 * S);
    ImGui::PopClipRect();
    drawScrollbar();
}

void App::drawMixer(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float scaleW = 30 * S, faderW = 40 * S, gap1 = 30 * S, barW = 12 * S, barGap = 3 * S, pairW = barW * 2 + barGap,
                scale2W = 26 * S;
    const float total = scaleW + faderW + gap1 + pairW + scale2W;
    const float x0 = std::floor(a.x + ((b.x - a.x) - total) * 0.5f);
    const float fx = x0 + scaleW, outX = fx + faderW + gap1, sx = outX + pairW + 9 * S;

    float y = a.y;
    textCentered(dl, fSmall_, ImVec2(fx - 10 * S, y), ImVec2(fx + faderW + 10 * S, y + 14 * S), C::dim, "VOLUME");
    textCentered(dl, fSmall_, ImVec2(outX - 6 * S, y), ImVec2(outX + pairW + 6 * S, y + 14 * S), C::dim, "SAÍDA");
    y += 20 * S;

    const float ledH = 16 * S;
    if (clipLed("##clipout", ImVec2(outX - 3 * S, y), ImVec2(pairW + 6 * S, ledH), outL_, outR_)) {
        outL_.reset();
        outR_.reset();
    }
    {
        std::string g = fmtDb(gainDb_ <= kGainMinDb + 0.05f ? -120.f : gainDb_) + " dB";
        ImVec2 ga(fx - 10 * S, y - 1 * S), gb(fx + faderW + 10 * S, y + ledH + 1 * S);
        dl->AddRectFilled(ga, gb, gainDb_ > 0.05f ? withAlpha(C::orange, 0.18f) : C::panel3, 5 * S);
        textCentered(dl, fSmall_, ga, gb, gainDb_ > 0.05f ? C::orange : C::text, g.c_str());
    }
    y += ledH + 12 * S;

    const float bottomH = 34 * S;
    const float h = std::max(70 * S, b.y - y - bottomH);
    drawFader(ImVec2(fx, y), ImVec2(faderW, h));

    const float mTop = y + 15 * S, mH = h - 30 * S;
    drawMeter(ImVec2(outX, mTop), ImVec2(barW, mH), outL_);
    drawMeter(ImVec2(outX + barW + barGap, mTop), ImVec2(barW, mH), outR_);
    std::vector<float> usedY;
    for (float t : {0.f, -60.f, -12.f, -24.f, -36.f, -48.f, -3.f, -6.f, -18.f}) {  // em ordem de prioridade
        float yy = mTop + mH - (t + 60.f) / 60.f * mH;
        bool crowded = false;
        for (float u : usedY) crowded |= std::fabs(u - yy) < fSmall_->FontSize + 1 * S;
        if (crowded) continue;
        usedY.push_back(yy);
        char lbl[8];
        snprintf(lbl, sizeof lbl, "%d", (int)t);
        text(dl, fSmall_, ImVec2(sx, yy - fSmall_->FontSize * 0.5f), t == 0.f ? C::text : C::faint, lbl);
    }

    y += h + 10 * S;
    float mx = std::max(outL_.maxDb, outR_.maxDb);
    bool over = mx >= -0.001f;
    ImVec2 ra(outX - 8 * S, y), rb(outX + pairW + 8 * S, y + 20 * S);
    ImGui::SetCursorScreenPos(ra);
    if (ImGui::InvisibleButton("##rout", ImVec2(rb.x - ra.x, rb.y - ra.y))) {
        outL_.reset();
        outR_.reset();
    }
    dl->AddRectFilled(ra, rb, over ? withAlpha(C::rec, 0.22f) : mx > -3.f ? withAlpha(C::orange, 0.18f) : C::panel3, 5 * S);
    textCentered(dl, fSmall_, ra, rb, over ? C::rec : mx > -3.f ? C::orange : C::text, fmtDb(mx).c_str());
    if (ImGui::IsItemHovered()) ImGui::SetItemTooltip("Pico máximo (dBFS). Clique para zerar.");
}

// ============================================================================
// Pré-visualização
// ============================================================================
void App::drawPreview(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, C::bg);
    const float m = 22 * S;
    const ImVec2 ia(a.x + m, a.y + m), ib(b.x - m, b.y - m);
    if (ib.x - ia.x < 40 || ib.y - ia.y < 40) return;

    if (projW_ <= 0) {
        // estado vazio: área de soltar arquivos
        ImGui::SetCursorScreenPos(ia);
        const bool click = ImGui::InvisibleButton("##drop", ImVec2(ib.x - ia.x, ib.y - ia.y));
        const bool hov = ImGui::IsItemHovered() && !busy();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (click && !busy()) importMedia();
        dl->AddRectFilled(ia, ib, hov ? C::panel : withAlpha(C::panel, 0.6f), 16 * S);
        // contorno tracejado
        const ImU32 dc = hov ? withAlpha(C::accent, 0.7f) : C::faint;
        const float dash = 10 * S, gap = 7 * S, r = 16 * S;
        for (float x = ia.x + r; x < ib.x - r; x += dash + gap) {
            float e = std::min(x + dash, ib.x - r);
            dl->AddLine(ImVec2(x, ia.y), ImVec2(e, ia.y), dc, 1.5f * S);
            dl->AddLine(ImVec2(x, ib.y), ImVec2(e, ib.y), dc, 1.5f * S);
        }
        for (float y = ia.y + r; y < ib.y - r; y += dash + gap) {
            float e = std::min(y + dash, ib.y - r);
            dl->AddLine(ImVec2(ia.x, y), ImVec2(ia.x, e), dc, 1.5f * S);
            dl->AddLine(ImVec2(ib.x, y), ImVec2(ib.x, e), dc, 1.5f * S);
        }
        const ImVec2 c((ia.x + ib.x) * 0.5f, (ia.y + ib.y) * 0.5f - 24 * S);
        textCentered(dl, fIconXL_, ImVec2(c.x - 30, c.y - 30), ImVec2(c.x + 30, c.y + 30), C::text, ICON_FA_FILM);
        const char* l1 = "Arraste vídeos para cá ou clique para importar";
        const ImVec2 s1 = textSize(fBold_, l1);
        text(dl, fBold_, ImVec2(c.x - s1.x * 0.5f, c.y + 54 * S), C::text, l1);
        const char* l2 = "MP4, MOV, MKV, AVI, WebM, WMV, MTS e muitos outros  \xE2\x80\xA2  Ctrl+I";
        const ImVec2 s2 = textSize(fUI_, l2);
        text(dl, fUI_, ImVec2(c.x - s2.x * 0.5f, c.y + 78 * S), C::dim, l2);
        return;
    }

    // tela: proporção do vídeo final (já girado), encaixada na área
    const bool swap = rotation_ == 90 || rotation_ == 270;
    const double OW = swap ? projH_ : projW_, OH = swap ? projW_ : projH_;
    const double sc = std::min((ib.x - ia.x) / OW, (ib.y - ia.y) / OH);
    const float sw = (float)(OW * sc), sh = (float)(OH * sc);
    const ImVec2 c((ia.x + ib.x) * 0.5f, (ia.y + ib.y) * 0.5f);
    const ImVec2 sa(std::floor(c.x - sw * 0.5f), std::floor(c.y - sh * 0.5f)), sb(sa.x + sw, sa.y + sh);
    softShadow(dl, sa, sb, 6 * S, 16 * S, 0.14f, 5 * S);
    dl->AddRectFilled(sa, sb, C::screen, 4 * S);

    if (!frame_.black && previewTex_.srv) {
        // a imagem é encaixada no quadro do projeto (sem girar) e o conjunto todo gira
        int fx, fy, fw, fh;
        Img::fit(frame_.w, frame_.h, projW_, projH_, fx, fy, fw, fh);
        if (frame_.w * projH_ == frame_.h * projW_) fx = fy = 0, fw = projW_, fh = projH_;  // mesma proporção: tela cheia
        const double hw = projW_ * 0.5, hh = projH_ * 0.5;
        const double ang = rotation_ * 3.14159265358979 / 180.0, cs = std::cos(ang), sn = std::sin(ang);
        auto map = [&](double px, double py) {
            const double rx = px - hw, ry = py - hh;
            return ImVec2((float)(c.x + (rx * cs - ry * sn) * sc), (float)(c.y + (rx * sn + ry * cs) * sc));
        };
        dl->AddImageQuad(previewTex_.id(), map(fx, fy), map(fx + fw, fy), map(fx + fw, fy + fh), map(fx, fy + fh));
    }
    // clique na imagem toca/pausa
    ImGui::SetCursorScreenPos(sa);
    if (ImGui::InvisibleButton("##screen", ImVec2(std::max(1.f, sw), std::max(1.f, sh))) && !busy()) togglePlay();
    if (ImGui::IsItemHovered()) ImGui::SetItemTooltip(eng_.isPlaying() ? "Clique para pausar" : "Clique para tocar");
}

// ============================================================================
// Linha do tempo
// ============================================================================
void App::drawVideoClip(ImDrawList* dl, const Clip& c, ImVec2 a, ImVec2 b, bool ghost) {
    const Source* s = source(c.src);
    const float hdrH = 20 * S, r = 7 * S;
    const float al = ghost ? 0.55f : 1.f;
    const ImU32 base = C::accent;
    dl->AddRectFilled(a, b, withAlpha(base, 0.12f * al), r);
    // miniaturas
    const ImVec2 ba(a.x + 1, a.y + hdrH), bb(b.x - 1, b.y - 1);
    if (s && bb.y > ba.y + 4) {
        Texture* t = thumbTexture(c.src);
        if (t && s->thumbH > 0 && !s->thumbTimes.empty()) {
            const float th = bb.y - ba.y, tw = std::max(8.f, th * s->thumbW / s->thumbH);
            const int n = (int)s->thumbTimes.size();
            dl->PushClipRect(ImVec2(std::max(ba.x, laneL_), ba.y), ImVec2(std::min(bb.x, laneL_ + laneW_), bb.y), true);
            int k0 = (int)std::floor((std::max(ba.x, laneL_) - a.x) / tw);
            for (int k = std::max(0, k0);; ++k) {
                const float xt = a.x + k * tw;
                if (xt > std::min(bb.x, laneL_ + laneW_)) break;
                const double tSrc = c.in + (xt + tw * 0.5 - a.x) * tpp_;
                const int i = std::clamp((int)std::floor(tSrc / std::max<int64_t>(1, s->duration) * n), 0, n - 1);
                const float u0 = (float)((i % s->thumbCols) * s->thumbW) / s->atlasW;
                const float v0 = (float)((i / s->thumbCols) * s->thumbH) / s->atlasH;
                const float u1 = u0 + (float)s->thumbW / s->atlasW, v1 = v0 + (float)s->thumbH / s->atlasH;
                dl->AddImage(t->id(), ImVec2(xt, ba.y), ImVec2(xt + tw, bb.y), ImVec2(u0, v0), ImVec2(u1, v1),
                             withAlpha(C::white, ghost ? 0.5f : 0.92f));
            }
            dl->PopClipRect();
        }
    }
    dl->AddRectFilled(a, ImVec2(b.x, a.y + hdrH), withAlpha(base, 0.34f * al + 0.1f), r, ImDrawFlags_RoundCornersTop);
    dl->AddRect(a, b, withAlpha(base, 0.7f * al), r, 0, 1.f * S);
    std::string title = std::string(ICON_FA_GRIP_LINES_VERTICAL) + "  " + (s ? s->name : std::string("Carregando...")) +
                        "   " + fmtTime(c.len, false);
    dl->PushClipRect(ImVec2(std::max(a.x, laneL_), a.y), ImVec2(std::min(b.x, laneL_ + laneW_) - 4 * S, a.y + hdrH), true);
    text(dl, fSmall_, ImVec2(std::max(a.x, laneL_) + 8 * S, a.y + (hdrH - fSmall_->FontSize) * 0.5f), C::text, title.c_str());
    dl->PopClipRect();
}

void App::drawAudioClip(ImDrawList* dl, const Clip& c, ImVec2 a, ImVec2 b, bool ghost) {
    const Source* s = source(c.src);
    const float hdrH = 20 * S, r = 7 * S;
    const float al = ghost ? 0.55f : 1.f;
    const ImU32 base = C::teal;
    dl->AddRectFilled(a, b, withAlpha(base, 0.10f * al), r);
    dl->AddRectFilled(a, ImVec2(b.x, a.y + hdrH), withAlpha(base, 0.30f * al + 0.08f), r, ImDrawFlags_RoundCornersTop);
    dl->AddRect(a, b, withAlpha(base, 0.65f * al), r, 0, 1.f * S);
    std::string title = std::string(ICON_FA_GRIP_LINES_VERTICAL) + "  " + (s ? s->name : std::string("Carregando...")) +
                        "   " + fmtTime(c.len, false);
    dl->PushClipRect(ImVec2(std::max(a.x, laneL_), a.y), ImVec2(std::min(b.x, laneL_ + laneW_) - 4 * S, a.y + hdrH), true);
    text(dl, fSmall_, ImVec2(std::max(a.x, laneL_) + 8 * S, a.y + (hdrH - fSmall_->FontSize) * 0.5f), C::text, title.c_str());
    dl->PopClipRect();
    if (!s || s->pcm.empty()) return;

    // forma de onda (com o volume aplicado; acima de 0 dBFS fica vermelha)
    const float wTop = a.y + hdrH + 4 * S, wBot = b.y - 4 * S, mid = (wTop + wBot) * 0.5f, half = (wBot - wTop) * 0.5f;
    if (half < 2) return;
    const float g = gainLinear();
    dl->AddLine(ImVec2(std::max(a.x, laneL_), mid), ImVec2(std::min(b.x, laneL_ + laneW_), mid), withAlpha(C::tealWave, 0.25f));
    const int px0 = (int)std::max(std::floor(a.x), laneL_), px1 = (int)std::min(std::ceil(b.x), laneL_ + laneW_);
    const ImU32 wc = withAlpha(C::tealWave, ghost ? 0.5f : 1.f);
    for (int px = px0; px < px1; ++px) {
        const double f0 = c.in + (px - a.x) * tpp_;
        int64_t la = (int64_t)std::floor(f0), lb = (int64_t)std::floor(f0 + tpp_);
        if (lb <= la) lb = la + 1;
        la = std::max<int64_t>(la, c.in);
        lb = std::min<int64_t>(lb, c.in + c.len);
        if (lb <= la) continue;
        float lo, hi;
        s->peaks.range(s->pcm, la, lb, lo, hi);
        lo *= g;
        hi *= g;
        const bool over = hi > 1.f || lo < -1.f;
        float y0 = mid - std::min(hi, 1.f) * half, y1 = mid - std::max(lo, -1.f) * half;
        if (y1 - y0 < 1.f) y1 = y0 + 1.f;
        dl->AddRectFilled(ImVec2((float)px, y0), ImVec2((float)px + 1.f, y1), over ? C::rec : wc);
    }
}

void App::drawTimeline(ImVec2 a, ImVec2 b) {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 m = io.MousePos;
    const float headW = 46 * S, rulerH = 28 * S, scrollH = 16 * S, gap = 6 * S;
    laneL_ = a.x + headW;
    laneW_ = b.x - laneL_;
    const ImVec2 ra(laneL_, a.y), rb(b.x, a.y + rulerH);
    const float lanesTop = rb.y + gap, lanesBot = b.y - scrollH - gap;
    const float lh = std::max(30 * S, (lanesBot - lanesTop - gap) * 0.5f);
    vLaneY0_ = lanesTop;
    vLaneY1_ = lanesTop + lh;
    aLaneY0_ = vLaneY1_ + gap;
    aLaneY1_ = aLaneY0_ + lh;
    const ImVec2 sa(laneL_, b.y - scrollH), sb = b;
    const bool playing = eng_.isPlaying();
    const int64_t ft = frameTicks();

    // acompanha o cursor durante a reprodução
    if (playing && drag_ == Drag::None) {
        double px = tickToX((double)playhead_);
        if (px > b.x - 30 * S || px < laneL_) viewStart_ = std::max(0.0, playhead_ - laneW_ * 0.1 * tpp_);
    }
    // roda do mouse: rolar / Ctrl ou Alt = zoom
    if (ImGui::IsMouseHoveringRect(a, b) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        if (io.MouseWheel != 0.f && (io.KeyCtrl || io.KeyAlt)) zoomAt(std::max(m.x, laneL_), std::pow(0.8, io.MouseWheel));
        else if (io.MouseWheel != 0.f || io.MouseWheelH != 0.f) {
            float d = io.MouseWheelH != 0.f ? -io.MouseWheelH : -io.MouseWheel;
            viewStart_ = std::max(0.0, viewStart_ + d * 90 * S * tpp_);
        }
    }

    dl->AddRectFilled(a, b, C::bg);
    // faixas
    for (int l = 0; l < 2; ++l) {
        const float y0 = l == 0 ? vLaneY0_ : aLaneY0_, y1 = l == 0 ? vLaneY1_ : aLaneY1_;
        dl->AddRectFilled(ImVec2(a.x, y0), ImVec2(b.x, y1), C::panel);
        dl->AddRectFilled(ImVec2(a.x, y0), ImVec2(laneL_, y1), C::panel2);
        dl->AddLine(ImVec2(laneL_, y0), ImVec2(laneL_, y1), C::border);
        const ImVec2 ia(a.x + 9 * S, (y0 + y1) * 0.5f - 14 * S), ib(ia.x + 28 * S, ia.y + 28 * S);
        textCentered(dl, fIcon_, ia, ib, C::text, l == 0 ? ICON_FA_FILM : ICON_FA_VOLUME_HIGH);
        if (ImGui::IsMouseHoveringRect(ImVec2(a.x, y0), ImVec2(laneL_, y1)))
            ImGui::SetTooltip(l == 0 ? "Faixa de vídeo" : "Faixa de áudio");
    }

    // ---------------- régua ----------------
    dl->AddRectFilled(ImVec2(a.x, a.y), rb, C::panel2);
    dl->AddLine(ImVec2(a.x, rb.y - 1), ImVec2(rb.x, rb.y - 1), C::border);
    const double pxPerSec = kSampleRate / tpp_;
    static const struct {
        double step;
        int div;
    } steps[] = {{0.01, 5}, {0.02, 4}, {0.05, 5}, {0.1, 5}, {0.2, 4},  {0.5, 5},   {1, 4},     {2, 4},
                 {5, 5},    {10, 5},   {15, 3},   {30, 3},  {60, 4},   {120, 4},   {300, 5},   {600, 5},
                 {1200, 4}, {1800, 3}, {3600, 4}};
    double step = 3600;
    int div = 4;
    for (auto& s : steps)
        if (s.step * pxPerSec >= 90 * S) {
            step = s.step;
            div = s.div;
            break;
        }
    const double minor = step / div;
    const double t0 = viewStart_ / kSampleRate;
    int64_t i0 = (int64_t)std::floor(t0 / minor);
    dl->PushClipRect(ImVec2(laneL_, a.y), b, true);
    for (int64_t i = i0;; ++i) {
        double t = i * minor;
        float x = (float)tickToX(t * kSampleRate);
        if (x > b.x) break;
        bool major = (i % div) == 0;
        dl->AddLine(ImVec2(x, rb.y - (major ? 10 : 5) * S), ImVec2(x, rb.y - 1), major ? C::dim : C::faint);
        if (major) {
            dl->AddLine(ImVec2(x, vLaneY0_), ImVec2(x, aLaneY1_), C::grid);
            int64_t ms = (int64_t)std::llround(t * 1000.0);
            char lbl[32];
            if (step < 1.0) snprintf(lbl, sizeof lbl, "%d:%02d.%02d", (int)(ms / 60000), (int)(ms / 1000 % 60), (int)(ms % 1000 / 10));
            else snprintf(lbl, sizeof lbl, "%d:%02d", (int)(ms / 60000), (int)(ms / 1000 % 60));
            text(dl, fSmall_, ImVec2(x + 4 * S, a.y + 6 * S), C::dim, lbl);
        }
    }

    // ---------------- clipes ----------------
    const float pad = 5 * S;
    auto clipRect = [&](const Clip& c, int lane, ImVec2& ca, ImVec2& cb) {
        const float y0 = lane == kVideo ? vLaneY0_ : aLaneY0_, y1 = lane == kVideo ? vLaneY1_ : aLaneY1_;
        ca = ImVec2((float)tickToX((double)c.start), y0 + pad);
        cb = ImVec2((float)tickToX((double)c.end()), y1 - pad);
    };
    // versão "em edição" de um clipe (enquanto é movido ou aparado)
    auto edited = [&](const Clip& orig, int64_t d) {
        Clip c = orig;
        if (drag_ == Drag::Move) c.start = orig.start + d;
        else if (drag_ == Drag::TrimL) {
            c.start = orig.start + d;
            c.in = orig.in + d;
            c.len = orig.len - d;
        } else if (drag_ == Drag::TrimR) {
            c.len = orig.len + d;
        }
        return c;
    };
    const bool editing = (drag_ == Drag::Move && dragStarted_) || drag_ == Drag::TrimL || drag_ == Drag::TrimR;
    auto inGroup = [&](int lane, const Clip& c) {
        for (const LaneClip& g : dragGroup_)
            if (g.lane == lane && g.c == c) return true;
        return false;
    };
    for (int lane : {kVideo, kAudio}) {
        const Lane& L = lane == kVideo ? video_ : audio_;
        for (int i = 0; i < (int)L.clips.size(); ++i) {
            const Clip& c = L.clips[i];
            const bool isDragged = editing && inGroup(lane, c);
            ImVec2 ca, cb;
            clipRect(c, lane, ca, cb);
            if (cb.x < laneL_ - 10 || ca.x > b.x + 10) continue;
            if (isDragged && drag_ == Drag::Move) {  // lugar de origem: só o contorno
                dl->AddRect(ca, cb, withAlpha(lane == kVideo ? C::accent : C::teal, 0.35f), 7 * S, 0, 1.f * S);
                continue;
            }
            if (isDragged) continue;
            softShadow(dl, ca, cb, 7 * S, 4 * S, 0.10f, 2 * S);  // sombra suave sob o clipe
            dl->AddRectFilled(ca, cb, C::panel, 7 * S);
            if (lane == kVideo) drawVideoClip(dl, c, ca, cb, false);
            else drawAudioClip(dl, c, ca, cb, false);
            if (isSelected(lane, c)) dl->AddRect(ca, cb, C::accentHi, 7 * S, 0, 2.f * S);
        }
    }
    if (editing) {
        for (const LaneClip& g : dragGroup_) {
            Clip c = edited(g.c, dragDelta_);
            ImVec2 ca, cb;
            clipRect(c, g.lane, ca, cb);
            softShadow(dl, ca, cb, 7 * S, drag_ == Drag::Move ? 7 * S : 4 * S, drag_ == Drag::Move ? 0.16f : 0.10f, 3 * S);
            dl->AddRectFilled(ca, cb, C::panel, 7 * S);
            if (g.lane == kVideo) drawVideoClip(dl, c, ca, cb, false);
            else drawAudioClip(dl, c, ca, cb, false);
            dl->AddRect(ca, cb, C::accentHi, 7 * S, 0, 2.f * S);
        }
    }
    // modo "mover tudo": marca o 0 (o que for arrastado para antes dele fica escondido)
    if (syncMode_) {
        const float zx = (float)tickToX(0.0);
        if (zx >= laneL_ - 1) dl->AddLine(ImVec2(zx + 1, vLaneY0_), ImVec2(zx + 1, aLaneY1_), C::accent, 2.f * S);
        for (const Lane* L : {&video_, &audio_})
            for (const Clip& c : L->clips)
                if (c.start < 0) {  // aviso discreto de conteúdo escondido antes do 0
                    const float y0 = L == &video_ ? vLaneY0_ : aLaneY0_;
                    text(dl, fSmall_, ImVec2(laneL_ + 4 * S, y0 + pad + 22 * S), C::accent, ICON_FA_CHEVRON_LEFT " oculto");
                    break;
                }
    }
    if (video_.empty()) textCentered(dl, fUI_, ImVec2(laneL_, vLaneY0_), ImVec2(b.x, vLaneY1_), C::faint, "Faixa de vídeo vazia");
    if (audio_.empty()) textCentered(dl, fUI_, ImVec2(laneL_, aLaneY0_), ImVec2(b.x, aLaneY1_), C::faint, "Faixa de áudio vazia");

    // seleção
    if (hasSel_) {
        float x0 = (float)tickToX((double)std::min(selA_, selB_)), x1 = (float)tickToX((double)std::max(selA_, selB_));
        if (selLanes_ & kVideo) dl->AddRectFilled(ImVec2(x0, vLaneY0_), ImVec2(x1, vLaneY1_), C::selFill);
        if (selLanes_ & kAudio) dl->AddRectFilled(ImVec2(x0, aLaneY0_), ImVec2(x1, aLaneY1_), C::selFill);
        dl->AddRectFilled(ImVec2(x0, a.y), ImVec2(x1, rb.y), withAlpha(C::accent, 0.35f));
        const float y0 = (selLanes_ & kVideo) ? vLaneY0_ : aLaneY0_, y1 = (selLanes_ & kAudio) ? aLaneY1_ : vLaneY1_;
        dl->AddLine(ImVec2(x0, y0), ImVec2(x0, y1), withAlpha(C::accentHi, 0.9f), 1.f);
        dl->AddLine(ImVec2(x1, y0), ImVec2(x1, y1), withAlpha(C::accentHi, 0.9f), 1.f);
    }
    // cursor de reprodução
    {
        float px = std::floor((float)tickToX((double)playhead_)) + 0.5f;
        dl->AddLine(ImVec2(px, a.y + 4 * S), ImVec2(px, aLaneY1_), C::playhead, 1.5f * S);
        dl->AddTriangleFilled(ImVec2(px - 6 * S, rb.y - 12 * S), ImVec2(px + 6 * S, rb.y - 12 * S), ImVec2(px, rb.y - 3 * S),
                              C::playhead);
    }
    dl->PopClipRect();

    // ---------------- divisória (altura da linha do tempo) ----------------
    {
        const ImVec2 da(a.x, a.y - 4 * S), db(b.x, a.y + 3 * S);
        ImGui::SetCursorScreenPos(da);
        ImGui::InvisibleButton("##splitter", ImVec2(db.x - da.x, db.y - da.y));
        const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (ImGui::IsItemActivated()) {
            dragY0_ = m.y;
            splitOrig_ = timelineH_;
        }
        if (ImGui::IsItemActive()) timelineH_ = std::max(kTimelineMinH, splitOrig_ - (m.y - dragY0_) / S);
        if (ImGui::IsItemDeactivated()) saveSettings();
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
            timelineH_ = kTimelineDefaultH;
            saveSettings();
        }
        if (hot) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            if (!ImGui::IsItemActive()) ImGui::SetTooltip("Arraste para mudar a altura da linha do tempo (duplo clique: padrão)");
        }
        dl->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, a.y), hot ? C::accent : C::border, hot ? 2.f * S : 1.f);
        const float hx = (laneL_ + b.x) * 0.5f;
        dl->AddRectFilled(ImVec2(hx - 18 * S, a.y - 2 * S), ImVec2(hx + 18 * S, a.y + 2 * S), hot ? C::accent : C::faint, 2 * S);
    }

    // ---------------- interação: régua ----------------
    ImGui::SetCursorScreenPos(ImVec2(ra.x, ra.y + 4 * S));
    ImGui::InvisibleButton("##ruler", ImVec2(rb.x - ra.x, rb.y - ra.y - 4 * S));
    if (ImGui::IsItemActive()) seek(xToTick(m.x));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    // ---------------- interação: faixas ----------------
    ImGui::SetCursorScreenPos(ImVec2(laneL_, vLaneY0_));
    ImGui::InvisibleButton("##lanes", ImVec2(laneW_, aLaneY1_ - vLaneY0_));
    const bool hovLanes = ImGui::IsItemHovered();
    const int hovLane = m.y < vLaneY1_ + gap * 0.5f ? kVideo : kAudio;
    const Lane& HL = hovLane == kVideo ? video_ : audio_;
    const int hovIdx = TL::at(HL, xToTick(m.x));
    // clipe sob o mouse (incluindo a margem das bordas para aparar)
    int edgeIdx = -1;
    bool edgeLeft = false;
    const float edgeTol = 6 * S;
    for (int i = 0; i < (int)HL.clips.size(); ++i) {
        const float x0 = (float)tickToX((double)HL.clips[i].start), x1 = (float)tickToX((double)HL.clips[i].end());
        if (x1 - x0 < edgeTol * 3) continue;
        if (std::fabs(m.x - x0) <= edgeTol) {
            edgeIdx = i;
            edgeLeft = true;
        } else if (std::fabs(m.x - x1) <= edgeTol) {
            edgeIdx = i;
            edgeLeft = false;
        }
    }
    const float laneY0 = hovLane == kVideo ? vLaneY0_ : aLaneY0_;
    const bool overHeader = hovIdx >= 0 && m.y >= laneY0 + pad && m.y <= laneY0 + pad + 20 * S;
    const bool idle = !busy();

    if (hovLanes && drag_ == Drag::None && idle) {
        if (syncMode_ && hovIdx >= 0) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetItemTooltip("Arraste para mover vídeo e áudio juntos (pode passar antes do 0)");
        } else if (edgeIdx >= 0 && !syncMode_) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            ImGui::SetItemTooltip("Arraste para aparar o clipe");
        } else if (overHeader) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetItemTooltip("Clique para selecionar o clipe (Ctrl+clique: soma à seleção)\nArraste para mover a seleção");
        }
    }

    auto buildSnaps = [&] {
        snapPoints_.clear();
        snapPoints_.push_back(0);
        snapPoints_.push_back(playhead_);
        for (int lane : {kVideo, kAudio}) {
            const Lane& L = lane == kVideo ? video_ : audio_;
            for (const Clip& c : L.clips) {
                if (inGroup(lane, c)) continue;
                snapPoints_.push_back(c.start);
                snapPoints_.push_back(c.end());
            }
        }
    };
    // ajusta 'd' para que um dos pontos 'edges' (somados a d) encoste num ponto de imã próximo
    auto snap = [&](int64_t d, std::initializer_list<int64_t> edges) {
        const double tol = 8 * S * tpp_;
        int64_t best = d;
        double bestDist = tol;
        for (int64_t e : edges)
            for (int64_t p : snapPoints_) {
                const double dist = std::fabs((double)(e + d - p));
                if (dist < bestDist) {
                    bestDist = dist;
                    best = p - e;
                }
            }
        return best;
    };
    // grupo que se move junto com o clipe clicado
    auto buildGroup = [&](int lane, const Clip& c) {
        dragGroup_.clear();
        if (syncMode_) {  // tudo
            for (const Clip& x : video_.clips) dragGroup_.push_back({kVideo, x});
            for (const Clip& x : audio_.clips) dragGroup_.push_back({kAudio, x});
        } else if (isSelected(lane, c)) {  // os clipes selecionados (que ainda existem)
            for (const LaneClip& sc : selClips_) {
                const Lane& L = sc.lane == kVideo ? video_ : audio_;
                if (std::find(L.clips.begin(), L.clips.end(), sc.c) != L.clips.end()) dragGroup_.push_back(sc);
            }
        } else if (hasSel_ && (selLanes_ & lane) && c.start < std::max(selA_, selB_) && c.end() > std::min(selA_, selB_)) {
            // clipe dentro da área selecionada: leva todos os clipes tocados pela seleção
            const int64_t sa = std::min(selA_, selB_), sb = std::max(selA_, selB_);
            for (int ln : {kVideo, kAudio}) {
                if (!(selLanes_ & ln)) continue;
                for (const Clip& x : (ln == kVideo ? video_ : audio_).clips)
                    if (x.start < sb && x.end() > sa) dragGroup_.push_back({ln, x});
            }
        } else {
            dragGroup_.push_back({lane, c});
        }
    };

    if (ImGui::IsItemActivated() && idle) {
        dragX0_ = m.x;
        dragDelta_ = 0;
        dragStarted_ = false;
        dragLane_ = hovLane;
        if (syncMode_ && hovIdx >= 0) {
            drag_ = Drag::Move;
            dragOrig_ = HL.clips[hovIdx];
            buildGroup(hovLane, dragOrig_);
            buildSnaps();
        } else if (edgeIdx >= 0 && !syncMode_) {
            drag_ = edgeLeft ? Drag::TrimL : Drag::TrimR;
            dragOrig_ = HL.clips[edgeIdx];
            dragGroup_ = {{hovLane, dragOrig_}};  // aparar: só o clipe (faixas independentes)
            buildSnaps();
        } else if (overHeader) {
            drag_ = Drag::Move;
            dragOrig_ = HL.clips[hovIdx];
            buildGroup(hovLane, dragOrig_);
            buildSnaps();
        } else {
            drag_ = Drag::Select;
            selStartLane_ = hovLane;
            const int64_t f = xToTick(m.x);
            if (io.KeyShift && hasSel_) {
                selB_ = f;
            } else {
                selA_ = selB_ = f;
                hasSel_ = false;
                selLanes_ = hovLane;
            }
        }
    }
    if (ImGui::IsItemActive()) {
        const int64_t raw = (int64_t)std::llround((m.x - dragX0_) * tpp_);
        if (drag_ == Drag::Move) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            if (std::fabs(m.x - dragX0_) > 3 * S) dragStarted_ = true;  // abaixo disso é um clique
            int64_t d = snap(raw, {dragOrig_.start, dragOrig_.end()});
            int64_t minStart = INT64_MAX, maxEnd = INT64_MIN;
            for (const LaneClip& g : dragGroup_) {
                minStart = std::min(minStart, g.c.start);
                maxEnd = std::max(maxEnd, g.c.end());
            }
            if (syncMode_) d = std::max(d, std::max<int64_t>(ft, 1) - maxEnd);  // pode passar do 0, mas algo fica visível
            else d = std::max(d, std::min<int64_t>(0, -minStart));             // normalmente não passa do 0
            dragDelta_ = dragStarted_ ? d : 0;
        } else if (drag_ == Drag::TrimL || drag_ == Drag::TrimR) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            const bool left = drag_ == Drag::TrimL;
            int64_t d = snap(raw, {left ? dragOrig_.start : dragOrig_.end()});
            const int64_t minLen = std::max<int64_t>(ft, 1);
            const Clip& o = dragOrig_;
            const Lane& L = dragLane_ == kVideo ? video_ : audio_;
            const int idx = (int)(std::find(L.clips.begin(), L.clips.end(), o) - L.clips.begin());
            const Source* src = source(o.src);
            const int64_t srcLen = src ? src->duration : o.in + o.len;
            if (left) {
                const int64_t prevEnd = idx > 0 ? L.clips[idx - 1].end() : (o.start < 0 ? INT64_MIN / 4 : 0);
                d = std::max({d, -o.in, prevEnd - o.start});  // não passa do começo da mídia nem do clipe anterior
                d = std::min(d, o.len - minLen);
            } else {
                const int64_t nextStart = idx + 1 < (int)L.clips.size() ? L.clips[idx + 1].start : INT64_MAX / 4;
                d = std::min({d, srcLen - (o.in + o.len), nextStart - o.end()});  // nem do fim da mídia/próximo clipe
                d = std::max(d, minLen - o.len);
            }
            dragDelta_ = d;
            dragStarted_ = true;
        } else if (drag_ == Drag::Select) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
            if (m.x > b.x - 20 * S) viewStart_ += (m.x - (b.x - 20 * S)) * tpp_ * 0.5;
            if (m.x < laneL_ + 20 * S) viewStart_ = std::max(0.0, viewStart_ - ((laneL_ + 20 * S) - m.x) * tpp_ * 0.5);
            selB_ = xToTick(m.x);
            selLanes_ = selStartLane_ | (m.y < vLaneY1_ + gap * 0.5f ? kVideo : kAudio);
            if (std::fabs(m.x - dragX0_) > 3 * S) {
                hasSel_ = true;
                if (!syncMode_) selClips_.clear();
            }
        }
    }
    if (ImGui::IsItemDeactivated() && drag_ != Drag::None) {
        if (drag_ == Drag::Move && !dragStarted_) {
            if (!syncMode_) {  // clique na barra do clipe: seleciona só ele (Ctrl: soma/tira da seleção)
                const LaneClip lc{dragLane_, dragOrig_};
                if (io.KeyCtrl) {
                    auto it = std::find_if(selClips_.begin(), selClips_.end(),
                                           [&](const LaneClip& x) { return x.lane == lc.lane && x.c == lc.c; });
                    if (it != selClips_.end()) selClips_.erase(it);
                    else selClips_.push_back(lc);
                } else {
                    selClips_ = {lc};
                }
                hasSel_ = false;
            }
        } else if ((drag_ == Drag::Move || drag_ == Drag::TrimL || drag_ == Drag::TrimR) && dragDelta_ != 0) {
            Lane v = video_, au = audio_;
            std::vector<LaneClip> moved;
            for (const LaneClip& g : dragGroup_) {  // tira todos do lugar antigo...
                Lane& L = g.lane == kVideo ? v : au;
                auto it = std::find(L.clips.begin(), L.clips.end(), g.c);
                if (it != L.clips.end()) L.clips.erase(it);
                moved.push_back({g.lane, edited(g.c, dragDelta_)});
            }
            for (const LaneClip& g : moved) TL::overwrite(g.lane == kVideo ? v : au, {g.c});  // ...e põe no novo
            pushUndo();
            {
                std::lock_guard<std::mutex> lk(eng_.mutex());
                video_ = std::move(v);
                audio_ = std::move(au);
            }
            dirty_ = true;
            hasSel_ = false;
            if (syncMode_ || drag_ == Drag::Move) selClips_ = moved;  // a seleção acompanha os clipes movidos
            else selClips_.clear();
            timelineChanged();
        } else if (drag_ == Drag::Select) {
            if (!hasSel_ || selA_ == selB_) {
                hasSel_ = false;
                if (!syncMode_) selClips_.clear();
                seek(selA_);
            } else {
                if (selA_ > selB_) std::swap(selA_, selB_);
                seek(selA_);
            }
        }
        drag_ = Drag::None;
        dragGroup_.clear();
    }

    // ---------------- barra de rolagem ----------------
    dl->AddRectFilled(ImVec2(a.x, sa.y), sb, C::bg);
    const double viewTicks = laneW_ * tpp_;
    const double content = std::max({(double)contentEnd(), (double)playhead_, viewStart_ + viewTicks}) + viewTicks * 0.25;
    const float trackW = sb.x - sa.x - 8 * S;
    const float thumbW = std::max(30.f * S, (float)(viewTicks / content) * trackW);
    const float thumbX = sa.x + 4 * S + (float)(viewStart_ / std::max(1.0, content - viewTicks)) * (trackW - thumbW);
    ImGui::SetCursorScreenPos(sa);
    ImGui::InvisibleButton("##scroll", ImVec2(sb.x - sa.x, sb.y - sa.y));
    if (ImGui::IsItemActivated()) {
        dragX0_ = m.x;
        scrollOrig_ = viewStart_;
        if (m.x < thumbX || m.x > thumbX + thumbW)
            scrollOrig_ = viewStart_ = std::max(0.0, (m.x - sa.x - thumbW * 0.5) / (trackW - thumbW) * (content - viewTicks));
    }
    if (ImGui::IsItemActive())
        viewStart_ = std::max(0.0, scrollOrig_ + (m.x - dragX0_) / std::max(1.f, trackW - thumbW) * (content - viewTicks));
    bool sh = ImGui::IsItemHovered() || ImGui::IsItemActive();
    dl->AddRectFilled(ImVec2(thumbX, sa.y + 4 * S), ImVec2(thumbX + thumbW, sb.y - 4 * S), sh ? C::hover : C::panel3, 4 * S);
}

// ============================================================================
// Barra de status e sobreposições
// ============================================================================
void App::drawStatusBar(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, C::panel);
    const float cy = (a.y + b.y) * 0.5f - fSmall_->FontSize * 0.5f;
    std::string left = std::string("v") + APP_VERSION;
    if (projW_ > 0) {
        char r[64];
        snprintf(r, sizeof r, "  \xE2\x80\xA2  %d \xC3\x97 %d  \xE2\x80\xA2  ", projW_, projH_);
        left += r + fmtFps(fpsNum_, fpsDen_);
    }
    left += std::string("  \xE2\x80\xA2  48 kHz  \xE2\x80\xA2  ") + eng_.backendName();
    text(dl, fSmall_, ImVec2(a.x + 18 * S, cy), C::dim, left.c_str());

    const char* hints = ICON_FA_KEYBOARD "   Espaço tocar   S dividir   Arrastar selecionar   Delete apagar   "
                                         "Ctrl+X/V mover   ← → quadro a quadro   Ctrl+Z desfazer";
    ImVec2 hs = textSize(fSmall_, hints);
    float hx = (a.x + b.x) * 0.5f - hs.x * 0.5f;
    std::string right;
    if (hasSel_) right = "Seleção: " + fmtTime(std::abs(selB_ - selA_));
    else if (contentEnd() > 0) right = "Duração: " + fmtTime(contentEnd());
    ImVec2 rs = textSize(fSmall_, right.c_str());
    if (hx > a.x + 18 * S + textSize(fSmall_, left.c_str()).x + 20 * S && hx + hs.x < b.x - rs.x - 30 * S)
        text(dl, fSmall_, ImVec2(hx, cy), C::faint, hints);
    text(dl, fSmall_, ImVec2(b.x - rs.x - 18 * S, cy), C::dim, right.c_str());
}

void App::drawOverlays() {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 br(vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y);

    if (toastT_ > 0.f && !toastMsg_.empty()) {
        float alpha = std::min(1.f, toastT_ / 0.3f);
        std::string t = std::string(toastErr_ ? ICON_FA_CIRCLE_XMARK : ICON_FA_CIRCLE_CHECK) + "   " + toastMsg_;
        ImVec2 ts = textSize(fUI_, t.c_str());
        ImVec2 tb(br.x - 24 * S, br.y - 50 * S), ta(tb.x - ts.x - 32 * S, tb.y - ts.y - 20 * S);
        softShadow(dl, ta, tb, 12 * S, 12 * S, 0.16f * alpha, 4 * S);
        dl->AddRectFilled(ta, tb, withAlpha(C::panel, alpha), 12 * S);
        dl->AddRect(ta, tb, withAlpha(toastErr_ ? C::rec : C::accent, 0.7f * alpha), 10 * S, 0, 1.f * S);
        text(dl, fUI_, ImVec2(ta.x + 16 * S, ta.y + 10 * S), withAlpha(toastErr_ ? C::errText : C::text, alpha), t.c_str());
    }

    // progresso (importação ou exportação)
    if (exporting_ || importing_) {
        const float prog = exporting_ ? exportProgress_.load() : importProgress_.load();
        std::string title;
        if (exporting_) {
            char t[64];
            snprintf(t, sizeof t, "%s   Exportando... %d%%", ICON_FA_FILE_EXPORT, (int)(prog * 100.f));
            title = t;
        } else {
            char t[64];
            snprintf(t, sizeof t, "%s   Importando", ICON_FA_FILE_IMPORT);
            title = t;
            if (importTotal_ > 1) title += " (" + std::to_string(importIndex_ + 1) + " de " + std::to_string(importTotal_) + ")";
            title += "... " + std::to_string((int)(prog * 100.f)) + "%";
        }
        const std::string sub = exporting_ ? Media::toUtf8(fs::path(exportPath_).filename().wstring())
                                           : Media::toUtf8(fs::path(importing_item_.path).filename().wstring());
        ImVec2 c(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f);
        ImVec2 a(c.x - 190 * S, c.y - 58 * S), b(c.x + 190 * S, c.y + 58 * S);
        dl->AddRectFilled(vp->WorkPos, br, IM_COL32(24, 30, 52, 70));
        softShadow(dl, a, b, 14 * S, 22 * S, 0.22f, 8 * S);
        dl->AddRectFilled(a, b, C::panel, 14 * S);
        dl->AddRect(a, b, C::border, 12 * S);
        text(dl, fBold_, ImVec2(a.x + 22 * S, a.y + 18 * S), C::text, title.c_str());
        dl->PushClipRect(ImVec2(a.x + 22 * S, a.y), ImVec2(b.x - 22 * S, b.y), true);
        text(dl, fSmall_, ImVec2(a.x + 22 * S, a.y + 42 * S), C::dim, sub.c_str());
        dl->PopClipRect();
        ImVec2 pa(a.x + 22 * S, b.y - 38 * S), pb(b.x - 22 * S, b.y - 30 * S);
        dl->AddRectFilled(pa, pb, C::well, 4 * S);
        dl->AddRectFilled(pa, ImVec2(pa.x + (pb.x - pa.x) * std::clamp(prog, 0.f, 1.f), pb.y), C::accent, 4 * S);
        textCentered(dl, fSmall_, ImVec2(a.x, b.y - 24 * S), ImVec2(b.x, b.y - 8 * S), C::faint, "Esc cancela");
    }
}
