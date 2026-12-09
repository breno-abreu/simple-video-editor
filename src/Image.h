// Image.h - ajustes de cor do vídeo (exposição, contraste, sombras, realces, saturação, temperatura, matiz, LUT 3D)
// e rotação de imagens RGBA.
// O mesmo código serve para a pré-visualização e para a exportação, então o arquivo final sai igual ao que se vê.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

struct VideoAdjust {
    float exposure = 0.f;     // EV, -2..+2
    float contrast = 0.f;     // -100..+100
    float shadows = 0.f;      // -100..+100
    float highlights = 0.f;   // -100..+100
    float saturation = 0.f;   // -100..+100 (-100 = preto e branco)
    float temperature = 0.f;  // -100 (azul) .. +100 (amarelo)
    float tint = 0.f;         // -100 (verde) .. +100 (magenta)
    bool neutral() const {
        return exposure == 0.f && contrast == 0.f && shadows == 0.f && highlights == 0.f && saturation == 0.f &&
               temperature == 0.f && tint == 0.f;
    }
    bool operator==(const VideoAdjust& o) const {
        return exposure == o.exposure && contrast == o.contrast && shadows == o.shadows && highlights == o.highlights &&
               saturation == o.saturation && temperature == o.temperature && tint == o.tint;
    }
};

// LUT 3D carregada de um arquivo .cube (aplicada no vídeo inteiro, antes dos ajustes).
struct Lut3D {
    int n = 0;                  // pontos por eixo
    float dmin[3] = {0, 0, 0}, dmax[3] = {1, 1, 1};
    std::vector<float> rgb;     // n*n*n*3, com R variando mais rápido (ordem do formato .cube)
    std::wstring path;
    std::string name;           // nome do arquivo (UTF-8), para a interface
};

namespace Img {

inline float srgbToLinear(float x) { return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f); }
inline float linearToSrgb(float x) { return x <= 0.0031308f ? x * 12.92f : 1.055f * std::pow(x, 1.f / 2.4f) - 0.055f; }

// Lê um arquivo .cube (LUT 3D, padrão Adobe/Resolve).
inline bool loadCube(const std::wstring& path, Lut3D& out, std::string& err) {
    std::ifstream f(path);
    if (!f) {
        err = "Não foi possível abrir o arquivo da LUT.";
        return false;
    }
    Lut3D l;
    l.path = path;
    std::string line;
    size_t want = 0;
    while (std::getline(f, line)) {
        size_t i = line.find_first_not_of(" \t\r");
        if (i == std::string::npos || line[i] == '#') continue;
        std::istringstream ls(line.substr(i));
        if (std::isalpha((unsigned char)line[i])) {
            std::string key;
            ls >> key;
            if (key == "LUT_3D_SIZE") {
                ls >> l.n;
                if (l.n < 2 || l.n > 256) {
                    err = "Tamanho de LUT inválido.";
                    return false;
                }
                want = (size_t)l.n * l.n * l.n * 3;
                l.rgb.reserve(want);
            } else if (key == "DOMAIN_MIN") ls >> l.dmin[0] >> l.dmin[1] >> l.dmin[2];
            else if (key == "DOMAIN_MAX") ls >> l.dmax[0] >> l.dmax[1] >> l.dmax[2];
            else if (key == "LUT_1D_SIZE") {
                err = "Só LUTs 3D são aceitas (este arquivo é uma LUT 1D).";
                return false;
            }
            continue;
        }
        float r, g, b;
        if (ls >> r >> g >> b) {
            l.rgb.push_back(r);
            l.rgb.push_back(g);
            l.rgb.push_back(b);
        }
    }
    if (l.n == 0 || l.rgb.size() != want) {
        err = "Arquivo .cube inválido ou incompleto.";
        return false;
    }
    for (int c = 0; c < 3; ++c)
        if (l.dmax[c] <= l.dmin[c]) {
            err = "Faixa (DOMAIN) inválida na LUT.";
            return false;
        }
    out = std::move(l);
    return true;
}

// Tudo o que é preciso para aplicar os ajustes num quadro, calculado uma vez por mudança.
struct ColorPipe {
    uint8_t curve[3][256];  // curva de tons de cada canal (exposição, balanço de branco, sombras/realces, contraste)
    bool curveOn = false;
    int sat = 256;          // saturação em ponto fixo (256 = sem mudança)
    const Lut3D* cube = nullptr;
    int ci[3][256];         // LUT 3D: índice inferior e fração (0..256) de cada valor de 8 bits, por canal
    int cf[3][256];
};

// Monta o pipeline: LUT 3D (se houver), depois as curvas por canal, depois a saturação.
inline void prepare(const VideoAdjust& a, const Lut3D* cube, ColorPipe& p) {
    const float t = a.temperature / 100.f, m = a.tint / 100.f;
    const float ev = std::pow(2.f, a.exposure);
    // balanço de branco em luz linear: quente = mais vermelho e menos azul; magenta = menos verde
    const float gain[3] = {ev * std::pow(2.f, 0.30f * t), ev * std::pow(2.f, -0.30f * m), ev * std::pow(2.f, -0.30f * t)};
    const float s = a.shadows / 100.f, h = a.highlights / 100.f, c = a.contrast / 100.f;
    const float k = std::pow(2.f, c * 1.6f);  // expoente da curva em "S"
    p.curveOn = a.exposure != 0.f || a.temperature != 0.f || a.tint != 0.f || s != 0.f || h != 0.f || c != 0.f;
    for (int ch = 0; ch < 3; ++ch) {
        float prev = 0.f;
        for (int i = 0; i < 256; ++i) {
            float x = i / 255.f;
            if (gain[ch] != 1.f) x = linearToSrgb(std::min(1.f, srgbToLinear(x) * gain[ch]));  // como na câmera
            // sombras: age mais perto de 1/3 do brilho; realces: mais perto de 2/3. Pesos com máximo 1.
            x += s * 0.35f * 6.75f * x * (1.f - x) * (1.f - x);
            x = std::clamp(x, 0.f, 1.f);
            x += h * 0.35f * 6.75f * x * x * (1.f - x);
            x = std::clamp(x, 0.f, 1.f);
            if (c != 0.f) x = x < 0.5f ? 0.5f * std::pow(2.f * x, k) : 1.f - 0.5f * std::pow(2.f * (1.f - x), k);
            x = std::max(prev, std::clamp(x, 0.f, 1.f));  // a curva nunca inverte os tons
            prev = x;
            p.curve[ch][i] = (uint8_t)std::lround(x * 255.f);
        }
    }
    p.sat = (int)std::lround(256.f * (1.f + a.saturation / 100.f));
    p.cube = cube && cube->n >= 2 ? cube : nullptr;
    if (p.cube)
        for (int ch = 0; ch < 3; ++ch)
            for (int i = 0; i < 256; ++i) {
                float f = (i / 255.f - cube->dmin[ch]) / (cube->dmax[ch] - cube->dmin[ch]) * (cube->n - 1);
                f = std::clamp(f, 0.f, (float)(cube->n - 1));
                int i0 = std::min((int)f, cube->n - 2);
                p.ci[ch][i] = i0;
                p.cf[ch][i] = (int)std::lround((f - i0) * 256.f);
            }
}

inline bool active(const ColorPipe& p) { return p.curveOn || p.sat != 256 || p.cube; }

// Aplica o pipeline em R, G e B de uma imagem RGBA (o alfa fica como está).
inline void process(uint8_t* rgba, size_t pixels, const ColorPipe& p) {
    const Lut3D* L = p.cube;
    const int n = L ? L->n : 0;
    for (size_t i = 0; i < pixels; ++i) {
        uint8_t* px = rgba + i * 4;
        int r = px[0], g = px[1], b = px[2];
        if (L) {  // interpolação trilinear na grade da LUT
            const int r0 = p.ci[0][r], g0 = p.ci[1][g], b0 = p.ci[2][b];
            const float fr = p.cf[0][r] / 256.f, fg = p.cf[1][g] / 256.f, fb = p.cf[2][b] / 256.f;
            const float* d = L->rgb.data();
            auto at = [&](int ri, int gi, int bi) { return d + (((size_t)bi * n + gi) * n + ri) * 3; };
            float o[3];
            const float* c000 = at(r0, g0, b0);
            const float* c100 = at(r0 + 1, g0, b0);
            const float* c010 = at(r0, g0 + 1, b0);
            const float* c110 = at(r0 + 1, g0 + 1, b0);
            const float* c001 = at(r0, g0, b0 + 1);
            const float* c101 = at(r0 + 1, g0, b0 + 1);
            const float* c011 = at(r0, g0 + 1, b0 + 1);
            const float* c111 = at(r0 + 1, g0 + 1, b0 + 1);
            for (int k = 0; k < 3; ++k) {
                const float x00 = c000[k] + (c100[k] - c000[k]) * fr, x10 = c010[k] + (c110[k] - c010[k]) * fr;
                const float x01 = c001[k] + (c101[k] - c001[k]) * fr, x11 = c011[k] + (c111[k] - c011[k]) * fr;
                const float y0 = x00 + (x10 - x00) * fg, y1 = x01 + (x11 - x01) * fg;
                o[k] = y0 + (y1 - y0) * fb;
            }
            r = std::clamp((int)(o[0] * 255.f + 0.5f), 0, 255);
            g = std::clamp((int)(o[1] * 255.f + 0.5f), 0, 255);
            b = std::clamp((int)(o[2] * 255.f + 0.5f), 0, 255);
        }
        if (p.curveOn) {
            r = p.curve[0][r];
            g = p.curve[1][g];
            b = p.curve[2][b];
        }
        if (p.sat != 256) {
            const int l = (54 * r + 183 * g + 19 * b) >> 8;  // luminância (BT.709)
            r = std::clamp(l + (((r - l) * p.sat) >> 8), 0, 255);
            g = std::clamp(l + (((g - l) * p.sat) >> 8), 0, 255);
            b = std::clamp(l + (((b - l) * p.sat) >> 8), 0, 255);
        }
        px[0] = (uint8_t)r;
        px[1] = (uint8_t)g;
        px[2] = (uint8_t)b;
    }
}

// Gira uma imagem RGBA 'rot' graus no sentido horário (0, 90, 180 ou 270).
inline void rotate(const uint8_t* src, int w, int h, int rot, std::vector<uint8_t>& dst, int& ow, int& oh) {
    rot = ((rot % 360) + 360) % 360;
    ow = (rot == 90 || rot == 270) ? h : w;
    oh = (rot == 90 || rot == 270) ? w : h;
    dst.resize((size_t)ow * oh * 4);
    const uint32_t* s = reinterpret_cast<const uint32_t*>(src);
    uint32_t* d = reinterpret_cast<uint32_t*>(dst.data());
    if (rot == 0) {
        std::memcpy(d, s, (size_t)w * h * 4);
    } else if (rot == 180) {
        const size_t n = (size_t)w * h;
        for (size_t i = 0; i < n; ++i) d[n - 1 - i] = s[i];
    } else if (rot == 90) {  // (x, y) -> (h-1-y, x)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) d[(size_t)x * ow + (h - 1 - y)] = s[(size_t)y * w + x];
    } else {  // 270: (x, y) -> (y, w-1-x)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) d[(size_t)(w - 1 - x) * ow + y] = s[(size_t)y * w + x];
    }
}

// Encaixa uma imagem w x h dentro de uma caixa W x H mantendo a proporção (sobra = faixas pretas).
inline void fit(int w, int h, int W, int H, int& fx, int& fy, int& fw, int& fh) {
    if (w <= 0 || h <= 0) {
        fx = fy = fw = fh = 0;
        return;
    }
    double sc = std::min((double)W / w, (double)H / h);
    fw = std::max(2, (int)std::lround(w * sc)) & ~1;
    fh = std::max(2, (int)std::lround(h * sc)) & ~1;
    fw = std::min(fw, W);
    fh = std::min(fh, H);
    fx = (W - fw) / 2;
    fy = (H - fh) / 2;
}

}  // namespace Img
