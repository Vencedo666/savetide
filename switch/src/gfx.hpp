// Desenho: formas arredondadas com borda suave, degradês, texto e imagens, tudo sobre SDL2.
// As medidas são sempre na tela de 1280x720; a saída real é 1920x1080 (K = 1,5).
#pragma once
#include <algorithm>
#include "lang.hpp"
#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>
#include <webp/demux.h>
#include <cstring>
#include <cmath>
#include <map>
#include <string>
#include <vector>
#ifdef __SWITCH__
#include <switch.h>
#endif
namespace gfx {
using std::string; using std::vector;
constexpr float K = 1.5f, PI = 3.14159265f;
struct Col { uint8_t r, g, b, a = 255; };
inline Col hex(uint32_t c, float a = 1) { return {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, (uint8_t)(a * 255)}; }
inline Col fade(Col c, float a) { c.a = c.a * a; return c; }
inline Col mix(Col a, Col b, float t) { t = std::min(1.f, std::max(0.f, t)); auto f = [&](int x, int y) { return (uint8_t)(x + (y - x) * t); }; return {f(a.r, b.r), f(a.g, b.g), f(a.b, b.b), f(a.a, b.a)}; }
struct P { float x, y; };
enum Face { Display, Text, Bold };
inline SDL_Renderer* R = nullptr;
inline P uvS{1, 1};
inline float alpha = 1;                    // transparência global (para janelas que aparecem)
inline string fontDir;
inline float big = 1;                      // letras maiores: aumenta todos os textos

inline SDL_Vertex vx(P p, Col c, float a = 1, P uv = {0, 0}) { return {{p.x * K, p.y * K}, {c.r, c.g, c.b, (uint8_t)(c.a * a * alpha)}, {uv.x, uv.y}}; }
inline void tris(const vector<SDL_Vertex>& v, const vector<int>& i, SDL_Texture* t = nullptr) { SDL_RenderGeometry(R, t, v.data(), v.size(), i.data(), i.size()); }

// Preenche um contorno convexo (ou em estrela) com degradê diagonal e borda esfumada de "soft" pixels.
inline void shape(const vector<P>& c, Col a, Col b, float soft = .8f, SDL_Texture* tex = nullptr) {
    int n = c.size(); float x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9; P m{0, 0};
    for (auto& p : c) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); y0 = std::min(y0, p.y); y1 = std::max(y1, p.y); m.x += p.x / n; m.y += p.y / n; }
    auto col = [&](P p) { return mix(a, b, ((p.x - x0) / (x1 - x0 + .01f) + (p.y - y0) / (y1 - y0 + .01f)) / 2); }; auto uv = [&](P p) { return P{.5f + ((p.x - x0) / (x1 - x0) - .5f) * uvS.x, .5f + ((p.y - y0) / (y1 - y0) - .5f) * uvS.y}; }; // uvS recorta o centro da imagem
    vector<SDL_Vertex> v{vx(m, col(m), 1, uv(m))}; vector<int> i; v.reserve(2 * n + 1); i.reserve(9 * n);
    for (int k = 0; k < n; k++) {
        P p = c[k], q = c[(k + n - 1) % n], s = c[(k + 1) % n]; float dx = s.x - q.x, dy = s.y - q.y, l = std::hypot(dx, dy) + 1e-4f, nx = dy / l, ny = -dx / l;
        P in{p.x - nx * .4f, p.y - ny * .4f}, out{p.x + nx * soft, p.y + ny * soft}; v.push_back(vx(in, col(p), 1, uv(p))); v.push_back(vx(out, col(p), 0, uv(p)));
        int A = 1 + k * 2, B = 1 + ((k + 1) % n) * 2; for (int z : {0, A, B, A, A + 1, B, B, A + 1, B + 1}) i.push_back(z);
    }
    tris(v, i, tex);
}
inline vector<P> rr(float x, float y, float w, float h, float r) {
    r = std::min(r, std::min(w, h) / 2); vector<P> o; const P c[4] = {{x + w - r, y + r}, {x + w - r, y + h - r}, {x + r, y + h - r}, {x + r, y + r}}; int s = std::max(5, (int)(r / 2.2f));
    for (int q = 0; q < 4; q++) for (int k = 0; k <= s; k++) { float a = -PI / 2 + q * PI / 2 + k * PI / 2 / s; o.push_back({c[q].x + cosf(a) * r, c[q].y + sinf(a) * r}); } return o;
}
inline void box(float x, float y, float w, float h, float r, Col a, Col b) { shape(rr(x, y, w, h, r), a, b); }
inline void box(float x, float y, float w, float h, float r, Col a) { box(x, y, w, h, r, a, a); }
inline void shadow(float x, float y, float w, float h, float r, float s, Col c) { shape(rr(x + s * .5f, y + s * .6f, w - s, h - s * .6f, r), c, c, s); }
inline void disc(float x, float y, float r, Col a, Col b) { vector<P> o; int n = std::max(16, (int)(r * 1.2f)); for (int k = 0; k < n; k++) o.push_back({x + cosf(k * 2 * PI / n) * r, y + sinf(k * 2 * PI / n) * r}); shape(o, a, b); }
// Mancha de luz do fundo: some devagar até a borda.
inline void glow(float x, float y, float r, Col c, float a) {
    const float rs[] = {0, .25f, .5f, .75f, 1}, as[] = {1, .84f, .5f, .16f, 0}; vector<SDL_Vertex> v; vector<int> i; const int n = 40;
    for (int q = 0; q < 5; q++) for (int k = 0; k < n; k++) v.push_back(vx({x + cosf(k * 2 * PI / n) * r * rs[q], y + sinf(k * 2 * PI / n) * r * rs[q]}, c, a * as[q]));
    for (int q = 0; q < 4; q++) for (int k = 0; k < n; k++) { int A = q * n + k, B = q * n + (k + 1) % n; for (int z : {A, B, A + n, B, A + n, B + n}) i.push_back(z); } tris(v, i);
}
// Faixa horizontal com espessura variável (a corrente entre as duas poças).
inline void ribbon(const vector<P>& top, const vector<P>& bot, Col a, Col b) {
    vector<SDL_Vertex> v; vector<int> i; int n = top.size(); for (int k = 0; k < n; k++) { Col c = mix(a, b, (float)k / (n - 1)); P t = top[k], u = bot[k]; v.push_back(vx({t.x, t.y - .8f}, c, 0)); v.push_back(vx({t.x, t.y + .3f}, c)); v.push_back(vx({u.x, u.y - .3f}, c)); v.push_back(vx({u.x, u.y + .8f}, c, 0)); }
    for (int k = 0; k + 1 < n; k++) for (int q = 0; q < 3; q++) { int A = k * 4 + q, B = A + 4; for (int z : {A, A + 1, B, A + 1, B, B + 1}) i.push_back(z); } tris(v, i);
}

// ---------- texto ----------
struct Tex { SDL_Texture* t = nullptr; float w = 0, h = 0; uint32_t used = 0; };
inline std::map<string, Tex> cache; inline uint32_t frameNo = 0; inline std::map<int, TTF_Font*> fonts;
inline TTF_Font* font(int face, int size) {
    int k = face * 1000 + size + (big > 1 ? 100000 : 0); auto& f = fonts[k]; if (f) return f; float px = size * K * big;
#ifdef __SWITCH__
    if (face == 3) { PlFontData d; if (R_SUCCEEDED(plGetSharedFontByType(&d, PlSharedFontType_Standard))) f = TTF_OpenFontRW(SDL_RWFromConstMem(d.address, d.size), 1, px); return f; }
#endif
    static const char* n[] = {"display.ttf", "text.ttf", "bold.ttf"}; f = TTF_OpenFont((fontDir + n[face > 2 ? 1 : face]).c_str(), px); return f;
}
inline TTF_Font* fontFor(const string& s, int face, int size) { // letras japonesas etc. usam a fonte do próprio console
    TTF_Font* f = font(face, size); for (size_t i = 0; i < s.size();) { unsigned char c = s[i]; int n = c < 128 ? 1 : c < 224 ? 2 : c < 240 ? 3 : 4; uint32_t u = n == 1 ? c : c & (0xFF >> (n + 1)); for (int k = 1; k < n && i + k < s.size(); k++) u = u << 6 | (s[i + k] & 63); if (f && !TTF_GlyphIsProvided32(f, u)) { auto g = font(3, size); return g ? g : f; } i += n; } return f;
}
inline float width(const string& s0, int size, int face = Text) { string s = lang::tr(s0); static std::map<string, float> m; if (m.size() > 4000) m.clear(); string k = std::to_string(face * 100 + size + (big > 1 ? 9000 : 0)) + s; auto i = m.find(k); if (i != m.end()) return i->second; int w = 0; auto f = fontFor(s, face, size); if (f) TTF_SizeUTF8(f, s.c_str(), &w, nullptr); return m[k] = w / K; }
inline void popChar(string& s) { while (!s.empty() && (s.back() & 0xC0) == 0x80) s.pop_back(); if (!s.empty()) s.pop_back(); }
inline string fit(string s, float max, int size, int face = Text) { auto width = [](const string& t, int a, int b) { return gfx::width("\x02" + t, a, b); }; if (width(s, size, face) <= max) return s; while (!s.empty() && width(s + "…", size, face) > max) popChar(s); while (!s.empty() && s.back() == ' ') s.pop_back(); return s + "…"; }
inline float text(const string& str, float x, float y, int size, Col c, int face = Text, float align = 0, float max = 0) { // align: 0 esquerda, .5 centro, 1 direita
    if (str.empty()) return 0; string s = lang::tr(str); if (max) s = fit(s, max, size, face); string k = std::to_string(face * 100 + size + (big > 1 ? 9000 : 0)) + s; auto& t = cache[k];
    if (!t.t) { auto f = fontFor(s, face, size); if (!f) return 0; SDL_Surface* u = TTF_RenderUTF8_Blended(f, s.c_str(), {255, 255, 255, 255}); if (!u) return 0; t.t = SDL_CreateTextureFromSurface(R, u); t.w = u->w; t.h = u->h; SDL_FreeSurface(u); SDL_SetTextureBlendMode(t.t, SDL_BLENDMODE_BLEND); }
    t.used = frameNo; SDL_SetTextureColorMod(t.t, c.r, c.g, c.b); SDL_SetTextureAlphaMod(t.t, c.a * alpha); SDL_FRect d{std::round(x * K - t.w * align), std::round(y * K), t.w, t.h}; SDL_RenderCopyF(R, t.t, nullptr, &d); return t.w / K;
}
inline vector<string> wrap(const string& s0, float max, int size, int face = Text) { string s; { size_t i = 0; while (true) { auto j = s0.find('\n', i); s += lang::tr(s0.substr(i, j == string::npos ? j : j - i)); if (j == string::npos) break; s += '\n'; i = j + 1; } } auto width = [](const string& t, int a, int b) { return gfx::width("\x02" + t, a, b); }; vector<string> o; string l, w; auto put = [&] { if (w.empty()) return; if (!l.empty() && width(l + " " + w, size, face) > max) { o.push_back(l); l = w; } else l += (l.empty() ? "" : " ") + w; w.clear(); }; for (char c : s) { if (c == ' ' || c == '\n') { put(); if (c == '\n') { o.push_back(l); l.clear(); } } else w += c; } put(); if (!l.empty()) o.push_back(l); return o; }
inline float para(const string& s, float x, float y, float max, int size, Col c, int face = Text, float align = 0) { for (auto& l : wrap(s, max, size, face)) { text("\x02" + l, x, y, size, c, face, align); y += size * 1.42f; } return y; }
// Capa animada (WebP): os quadros são lidos aos poucos (sem travar a tela), reduzidos e limitados a 72,
// e só onde a tela pede (capa grande e prévia). As miniaturas da lista ficam paradas no primeiro quadro.
struct Movie { WebPAnimDecoder* dec = nullptr; vector<uint8_t> data; vector<SDL_Texture*> f; vector<int> at; int w = 0, h = 0, sw = 0, sh = 0, n = 0, step = 1; unsigned used = 0; bool done = false, bad = false; };
inline std::map<string, Movie> anims;
inline vector<uint8_t> slurp(const string& p) { vector<uint8_t> b; SDL_RWops* f = SDL_RWFromFile(p.c_str(), "rb"); if (!f) return b; Sint64 n = SDL_RWsize(f); if (n > 0 && n < (32 << 20)) { b.resize(n); if (SDL_RWread(f, b.data(), 1, n) != (size_t)n) b.clear(); } SDL_RWclose(f); return b; }
inline bool animatedWebp(const vector<uint8_t>& b) { return b.size() > 30 && !memcmp(&b[0], "RIFF", 4) && !memcmp(&b[8], "WEBPVP8X", 8) && (b[20] & 2); }
inline SDL_Texture* frameTex(const uint8_t* rgba, int w, int h, int sw, int sh) {
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom((void*)rgba, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32); if (!s) return nullptr; SDL_Texture* t = nullptr;
    if (sw == w && sh == h) t = SDL_CreateTextureFromSurface(R, s); else if (SDL_Surface* d = SDL_CreateRGBSurfaceWithFormat(0, sw, sh, 32, SDL_PIXELFORMAT_RGBA32)) { if (SDL_SoftStretchLinear(s, nullptr, d, nullptr) == 0) t = SDL_CreateTextureFromSurface(R, d); SDL_FreeSurface(d); }
    SDL_FreeSurface(s); if (t) { SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); } return t;
}
inline bool animOpen(Movie& a, const string& p, float side) { // prepara a leitura; false = não é animada
    a.data = slurp(p); if (!animatedWebp(a.data)) { a.data.clear(); return false; } WebPData d{a.data.data(), a.data.size()}; WebPAnimDecoderOptions o; WebPAnimDecoderOptionsInit(&o); o.color_mode = MODE_RGBA; a.dec = WebPAnimDecoderNew(&d, &o); WebPAnimInfo in;
    if (!a.dec || !WebPAnimDecoderGetInfo(a.dec, &in) || !in.canvas_width || !in.canvas_height) { if (a.dec) WebPAnimDecoderDelete(a.dec); a.dec = nullptr; a.data.clear(); return false; }
    a.w = in.canvas_width; a.h = in.canvas_height; float k = std::min(1.f, side / std::max(a.w, a.h)); a.sw = std::max(1, (int)(a.w * k)); a.sh = std::max(1, (int)(a.h * k)); a.step = std::max(1u, (in.frame_count + 71) / 72); return true;
}
inline void animClose(Movie& a) { if (a.dec) WebPAnimDecoderDelete(a.dec); a.dec = nullptr; a.data.clear(); a.data.shrink_to_fit(); a.done = true; }
inline bool animStep(Movie& a, int frames) { // lê alguns quadros; true quando terminou
    for (int k = 0; k < frames && a.dec; k++) { uint8_t* buf; int ts; if (!WebPAnimDecoderHasMoreFrames(a.dec) || !WebPAnimDecoderGetNext(a.dec, &buf, &ts)) { animClose(a); break; }
        if (a.n++ % a.step == 0) { if (auto t = frameTex(buf, a.w, a.h, a.sw, a.sh)) { a.f.push_back(t); a.at.push_back(ts); } } else if (!a.at.empty()) a.at.back() = ts; } // quadro pulado: o anterior dura mais
    return a.done;
}
inline void freeAnim(Movie& a) { for (auto t : a.f) SDL_DestroyTexture(t); if (a.dec) WebPAnimDecoderDelete(a.dec); a = {}; }
inline SDL_Texture* image(const string& p, bool animate = false) { // imagens dos jogos; falha vira nullptr e a tela usa a inicial do nome
    auto& t = cache["img:" + p]; t.used = frameNo;
    if (!t.t && t.w == 0) { t.w = 1; t.t = IMG_LoadTexture(R, p.c_str()); if (t.t) SDL_SetTextureScaleMode(t.t, SDL_ScaleModeLinear);
        else { Movie a; if (animOpen(a, p, 600)) { animStep(a, 1); if (!a.f.empty()) { t.t = a.f[0]; a.f.clear(); } } freeAnim(a); } } // WebP animado: o SDL_image só abre o primeiro quadro assim
    if (!animate || !t.t) return t.t;
    auto& a = anims[p]; a.used = frameNo; if (a.bad) return t.t; if (!a.dec && !a.done && !animOpen(a, p, 400)) { a.bad = true; return t.t; }
    if (!a.done) { animStep(a, 3); return t.t; } if (a.f.empty() || a.at.back() <= 0) return t.t;
    int m = SDL_GetTicks() % a.at.back(); for (size_t i = 0; i < a.f.size(); i++) if (a.at[i] > m) return a.f[i]; return a.f.back();
}
inline void dropImages() { for (auto i = cache.begin(); i != cache.end();) if (i->first.rfind("img:", 0) == 0) { if (i->second.t) SDL_DestroyTexture(i->second.t); i = cache.erase(i); } else ++i; for (auto& [k, a] : anims) freeAnim(a); anims.clear(); }
inline void endFrame() { if (frameNo % 60 == 0) for (auto i = anims.begin(); i != anims.end();) if (frameNo - i->second.used > 90) { freeAnim(i->second); i = anims.erase(i); } else ++i; // animação fora da tela sai da memória
    if (++frameNo % 120 == 0 && cache.size() > 220) for (auto i = cache.begin(); i != cache.end();) if (frameNo - i->second.used > 240) { if (i->second.t) SDL_DestroyTexture(i->second.t); i = cache.erase(i); } else ++i; }
}
