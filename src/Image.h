// Image.h - ajustes de cor do vídeo (exposição, contraste, sombras, realces) e rotação de imagens RGBA.
// O mesmo código serve para a pré-visualização e para a exportação, então o arquivo final sai igual ao que se vê.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

struct VideoAdjust {
    float exposure = 0.f;    // EV, -2..+2
    float contrast = 0.f;    // -100..+100
    float shadows = 0.f;     // -100..+100
    float highlights = 0.f;  // -100..+100
    bool neutral() const { return exposure == 0.f && contrast == 0.f && shadows == 0.f && highlights == 0.f; }
    bool operator==(const VideoAdjust& o) const {
        return exposure == o.exposure && contrast == o.contrast && shadows == o.shadows && highlights == o.highlights;
    }
};

namespace Img {

inline float srgbToLinear(float x) { return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f); }
inline float linearToSrgb(float x) { return x <= 0.0031308f ? x * 12.92f : 1.055f * std::pow(x, 1.f / 2.4f) - 0.055f; }

// Curva de tons (igual para R, G e B) com os quatro ajustes, nesta ordem: exposição, sombras/realces, contraste.
inline void buildLut(const VideoAdjust& a, uint8_t lut[256]) {
    const float gain = std::pow(2.f, a.exposure);
    const float s = a.shadows / 100.f, h = a.highlights / 100.f, c = a.contrast / 100.f;
    const float k = std::pow(2.f, c * 1.6f);  // expoente da curva em "S"
    float prev = 0.f;
    for (int i = 0; i < 256; ++i) {
        float x = i / 255.f;
        if (a.exposure != 0.f) x = linearToSrgb(std::min(1.f, srgbToLinear(x) * gain));  // em luz linear, como na câmera
        // sombras: age mais perto de 1/3 do brilho; realces: mais perto de 2/3. Pesos com máximo 1.
        x += s * 0.35f * 6.75f * x * (1.f - x) * (1.f - x);
        x = std::clamp(x, 0.f, 1.f);
        x += h * 0.35f * 6.75f * x * x * (1.f - x);
        x = std::clamp(x, 0.f, 1.f);
        if (c != 0.f) x = x < 0.5f ? 0.5f * std::pow(2.f * x, k) : 1.f - 0.5f * std::pow(2.f * (1.f - x), k);
        x = std::max(prev, std::clamp(x, 0.f, 1.f));  // a curva nunca inverte os tons
        prev = x;
        lut[i] = (uint8_t)std::lround(x * 255.f);
    }
}

// Aplica a curva em R, G e B de uma imagem RGBA (o alfa fica como está).
inline void applyLut(uint8_t* rgba, size_t pixels, const uint8_t lut[256]) {
    for (size_t i = 0; i < pixels; ++i) {
        uint8_t* p = rgba + i * 4;
        p[0] = lut[p[0]];
        p[1] = lut[p[1]];
        p[2] = lut[p[2]];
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
