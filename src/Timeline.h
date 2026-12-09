// Timeline.h - modelo da linha do tempo: duas faixas (vídeo e áudio) feitas de clipes que apontam para trechos das mídias.
// O tempo é contado em "ticks" de 1/48000 s (a mesma taxa do áudio do projeto).
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

constexpr int kChannels = 2;        // áudio do projeto: estéreo intercalado (L,R,L,R...)
constexpr int kSampleRate = 48000;  // e também a unidade de tempo da linha do tempo

// Um trecho da mídia 'src' (índice na lista de mídias), colocado em 'start' na linha do tempo.
// Mostra a mídia de 'in' até 'in + len' (tempo da própria mídia).
struct Clip {
    int src = -1;
    int64_t start = 0, in = 0, len = 0;
    int64_t end() const { return start + len; }
    bool operator==(const Clip& o) const { return src == o.src && start == o.start && in == o.in && len == o.len; }
};

// Faixa: clipes ordenados por 'start', sem sobreposição.
struct Lane {
    std::vector<Clip> clips;
    bool empty() const { return clips.empty(); }
    int64_t end() const { return clips.empty() ? 0 : clips.back().end(); }
    bool operator==(const Lane& o) const { return clips == o.clips; }
};

namespace TL {

inline void sort(Lane& l) {
    std::sort(l.clips.begin(), l.clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
}

// Índice do clipe que contém o instante t (ou -1).
inline int at(const Lane& l, int64_t t) {
    for (int i = 0; i < (int)l.clips.size(); ++i)
        if (t >= l.clips[i].start && t < l.clips[i].end()) return i;
    return -1;
}

// Apaga [a, b) da faixa. ripple = true puxa o que vem depois para a esquerda (fecha o buraco).
inline bool erase(Lane& l, int64_t a, int64_t b, bool ripple) {
    if (b <= a) return false;
    bool changed = false;
    std::vector<Clip> out;
    out.reserve(l.clips.size() + 1);
    for (const Clip& c : l.clips) {
        if (c.end() <= a || c.start >= b) {
            out.push_back(c);
            continue;
        }
        changed = true;
        if (c.start < a) {  // pedaço antes do corte
            Clip L = c;
            L.len = a - c.start;
            out.push_back(L);
        }
        if (c.end() > b) {  // pedaço depois do corte
            Clip R = c;
            R.in = c.in + (b - c.start);
            R.start = b;
            R.len = c.end() - b;
            out.push_back(R);
        }
    }
    if (ripple) {
        for (Clip& c : out)
            if (c.start >= b) {
                c.start -= b - a;
                changed = true;
            }
    }
    l.clips = std::move(out);
    sort(l);
    return changed;
}

// Coloca os clipes na faixa por cima do que houver lá (sobrescreve).
inline void overwrite(Lane& l, const std::vector<Clip>& pieces) {
    for (const Clip& p : pieces) erase(l, p.start, p.end(), false);
    for (const Clip& p : pieces)
        if (p.len > 0) l.clips.push_back(p);
    sort(l);
}

// Divide o clipe que contém t em dois. Retorna true se dividiu.
inline bool split(Lane& l, int64_t t) {
    int i = at(l, t);
    if (i < 0 || t <= l.clips[i].start) return false;
    Clip R = l.clips[i];
    R.in += t - R.start;
    R.len = R.end() - t;
    R.start = t;
    l.clips[i].len = t - l.clips[i].start;
    l.clips.insert(l.clips.begin() + i + 1, R);
    return true;
}

// Cópia dos trechos dentro de [a, b), com 'start' relativo a 'a' (para a área de transferência).
inline std::vector<Clip> extract(const Lane& l, int64_t a, int64_t b) {
    std::vector<Clip> out;
    for (const Clip& c : l.clips) {
        int64_t s = std::max(a, c.start), e = std::min(b, c.end());
        if (e <= s) continue;
        Clip p = c;
        p.in = c.in + (s - c.start);
        p.start = s - a;
        p.len = e - s;
        out.push_back(p);
    }
    return out;
}

}  // namespace TL
