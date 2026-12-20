// SaveTide para Nintendo Switch: telas e controles. As regras de sincronização ficam em core.cpp.
#include <algorithm>
#include <atomic>
#include <cstring>
#include <ctime>
#include <mutex>
#include "core.hpp"
#include "gfx.hpp"
using namespace gfx; using core::Item; using core::Rev; using core::Error; using std::function; using std::to_string;
#ifndef VERSION
#define VERSION "0.7.0"
#endif

// ---------- temas (as mesmas cores do PC) ----------
struct Theme { const char *id, *name; Col deep, mid, g1, g2, g3, ink, soft, calm, calm2, neu, neu2, alert, onnew, veil, veil2, sheet; };
static const Theme THEMES[] = {
    {"mare", "Maré", hex(0x0d2b36), hex(0x174a55), hex(0x2b7f80), hex(0x3c5f8f), hex(0xc98a6b), hex(0xeef8f4), hex(0xa9c9c8), hex(0x7fd6c2), hex(0x4aa7a8), hex(0xffc08f), hex(0xf58f74), hex(0xff9aa2), hex(0x3d1c12), hex(0xecfaf6, .08f), hex(0xecfaf6, .16f), hex(0x143a45)},
    {"crepusculo", "Crepúsculo", hex(0x291a3a), hex(0x56305a), hex(0x8f4a78), hex(0x4a4391), hex(0xe08a6a), hex(0xfbf1f4), hex(0xd3b7c9), hex(0xc3a6f2), hex(0x8b76d6), hex(0xffc49a), hex(0xf9828a), hex(0xffe08a), hex(0x3f1620), hex(0xfff0f6, .08f), hex(0xfff0f6, .16f), hex(0x3a244f)},
    {"mata", "Mata", hex(0x15291f), hex(0x2b513b), hex(0x4c8a55), hex(0x27706c), hex(0xc7a552), hex(0xf3f8ea), hex(0xb9cdb0), hex(0xa9d98a), hex(0x5fa978), hex(0xffd97a), hex(0xf0a14f), hex(0xffa58f), hex(0x382505), hex(0xf4fce8, .08f), hex(0xf4fce8, .16f), hex(0x203e2f)},
    {"espuma", "Espuma", hex(0xe3f1f1), hex(0xcde4ea), hex(0xbfe9dc), hex(0xc3d6f4), hex(0xffdcc4), hex(0x12343d), hex(0x47686f), hex(0x6cc9b6), hex(0x3a9fa6), hex(0xffb27d), hex(0xf2805f), hex(0xb3203f), hex(0x3d1c12), hex(0xffffff, .5f), hex(0xffffff, .85f), hex(0xeef7f7)},
};
static const Theme* T = &THEMES[0];
using lang::tr; static string raw(const string& s) { return "\x02" + s; } // nome próprio: não traduz
static const Col DARK = hex(0x0c2a32);

// ---------- controles ----------
enum { A = 1, B = 2, X = 4, Y = 8, UP = 16, DOWN = 32, LEFT = 64, RIGHT = 128, L = 256, RR = 512, PLUS = 1024, MINUS = 2048, ZR = 4096, ZL = 8192 };
static int keys = 0; static bool tapped = false; static P tap{};
struct Hit { float x, y, w, h; function<void()> f; }; static vector<Hit> hits;
static void hit(float x, float y, float w, float h, function<void()> f) { hits.push_back({x, y, w, h, std::move(f)}); }

// ---------- estado ----------
static core::Engine* eng; static core::Model model; static bool loaded = false, quitting = false; static string failure;
static int sel = 0, rsel = 0; static bool history = false; static string emuFilter; static float now = 0, dt = 0;
struct Anim { float v = 0; bool init = false; float to(float t, float speed = 14) { if (!init || !eng->cfg.motion) { v = t; init = true; } else v += (t - v) * std::min(1.f, dt * speed); return v; } };
struct Toast { string s; float until; bool bad; }; static vector<Toast> toasts;
static void toast(const string& s, bool bad = false) { if (!toasts.empty() && toasts.back().s == s) toasts.pop_back(); if (!s.empty()) toasts.push_back({s, now + (bad ? 7.f : 3.5f), bad}); }
struct Opt { string label; function<void()> f; }; struct Modal { string title, text; vector<Opt> o; int sel = 0; float born = 0; }; static vector<Modal> modals;
static void ask(string t, string s, vector<Opt> o) { modals.push_back({std::move(t), std::move(s), std::move(o), 0, now}); }

// Tarefas demoradas rodam em outra linha de execução para a tela nunca travar.
struct Job { function<void()> work; function<void()> done; string err; core::Model m; std::atomic<bool> fin{false}; bool ok = false, soft = false; SDL_Thread* th = nullptr; };
static Job* job = nullptr; static std::mutex pm; static string progressText;
static int jobMain(void* p) { auto j = (Job*)p; try { j->work(); j->ok = true; } catch (const std::exception& e) { j->err = e.what(); } catch (...) { j->err = "erro inesperado"; } if (!j->soft) try { j->m = eng->model(); } catch (...) {} j->fin = true; return 0; }
static void lockExit(bool on) {
#ifdef __SWITCH__
    if (on) appletLockExit(); else appletUnlockExit(); appletSetMediaPlaybackState(on); // não dorme nem fecha no meio de uma troca
#endif
}
static void run(const string& label, function<void()> w, function<void()> d = [] {}, bool soft = false) {
    if (job) return; { std::lock_guard<std::mutex> g(pm); progressText = label; } job = new Job; job->work = std::move(w); job->done = std::move(d); job->soft = soft; lockExit(true);
    job->th = SDL_CreateThreadWithStackSize(jobMain, "tarefa", 2 << 20, job); if (!job->th) { jobMain(job); }
}
static std::atomic<bool> stopJob{false}; static bool canStop = false, coversTried = false;
static string selId; static vector<int> shown;
static void refilter() { shown.clear(); for (size_t i = 0; i < model.items.size(); i++) if (emuFilter.empty() || model.items[i].emu == emuFilter) shown.push_back(i); sel = 0; for (size_t i = 0; i < shown.size(); i++) if (model.items[shown[i]].id() == selId) sel = i; if (!shown.empty()) selId = model.items[shown[sel]].id(); }
// Busca sozinho, uma vez por abertura, as capas que faltam. B interrompe.
static void autoCovers() {
    if (coversTried || !loaded || !failure.empty() || eng->cfg.thumb == "save" || eng->coverTodo().empty()) return; coversTried = true; auto n = std::make_shared<int>(0); stopJob = false;
    run("Buscando capas", [n] { *n = eng->fetchCovers([] { return stopJob.load(); }); }, [n] { if (*n) toast(*n == 1 ? "1 capa nova" : to_string(*n) + " capas novas"); }); canStop = true;
}
static void pollJob() {
    if (!job || !job->fin) return; if (job->th) SDL_WaitThread(job->th, nullptr); lockExit(false); Job* j = job; job = nullptr;
    if (j->soft) { if (j->ok) j->done(); else toast(j->err, true); delete j; return; } // conexão e busca não mexem na lista
    if (j->ok) { model = j->m; loaded = true; failure.clear(); } else if (loaded) { model = j->m; toast(j->err, true); } else failure = j->err;
    canStop = false; dropImages(); refilter(); rsel = 0; if (j->ok) j->done(); delete j; if (!job) autoCovers();
}
static void reload() { run("Abrindo o cofre", [] { eng->refresh(); }); }

// ---------- textos ----------
static string when(int64_t ms) { bool en = lang::english; if (!ms) return en ? "never" : "nunca"; static const char* E[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"}; static const char* M[] = {"jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez"}; time_t t = ms / 1000; tm g{}; localtime_r(&t, &g); char b[64]; if (en) snprintf(b, 64, "%s %d, %d, %d:%02d %s", E[g.tm_mon], g.tm_mday, g.tm_year + 1900, g.tm_hour % 12 ? g.tm_hour % 12 : 12, g.tm_min, g.tm_hour < 12 ? "AM" : "PM"); else snprintf(b, 64, "%02d de %s. de %d, %02d:%02d", g.tm_mday, M[g.tm_mon], g.tm_year + 1900, g.tm_hour, g.tm_min); return b; }
static string ago(int64_t ms) { bool en = lang::english; if (!ms) return en ? "never" : "nunca"; int64_t s = (core::nowMs() - ms) / 1000; bool fut = s < 0; s = std::abs(s); if (s < 60) return en ? "just now" : "agora há pouco"; if (en) { struct { int n; const char* a; } V[] = {{31536000, "year"}, {2592000, "month"}, {86400, "day"}, {3600, "hour"}, {60, "minute"}}; for (auto& u : V) if (s >= u.n) { int64_t v = s / u.n; return (fut ? "in " : "") + to_string(v) + " " + u.a + (v == 1 ? "" : "s") + (fut ? "" : " ago"); } } struct { int n; const char *a, *b; } U[] = {{31536000, "ano", "anos"}, {2592000, "mês", "meses"}, {86400, "dia", "dias"}, {3600, "hora", "horas"}, {60, "minuto", "minutos"}}; for (auto& u : U) if (s >= u.n) { int64_t v = s / u.n; return (fut ? "em " : "há ") + to_string(v) + " " + (v == 1 ? u.a : u.b); } return ""; }
static string size(int64_t b) { char s[32]; if (b < 1048576) snprintf(s, 32, "%d KB", (int)std::max<int64_t>(1, b / 1024)); else { snprintf(s, 32, "%.1f MB", b / 1048576.0); if (!lang::english) for (char* p = s; *p; p++) if (*p == '.') *p = ','; } return s; }
static string emuName(const string& id) { auto i = model.emuNames.find(id); return i == model.emuNames.end() ? id : i->second; }
static const char* SHORT[] = {"Em dia", "Pronto para enviar", "Versão nova no cofre", "Ainda não enviado", "Só no cofre", "Precisa da sua escolha"};

static string keyboard(const string& title, const string& init, int max, bool num = false) {
#ifdef __SWITCH__
    SwkbdConfig k; char out[512] = ""; if (R_FAILED(swkbdCreate(&k, 0))) return "\x01"; swkbdConfigMakePresetDefault(&k); swkbdConfigSetHeaderText(&k, tr(title).c_str()); swkbdConfigSetInitialText(&k, init.c_str()); swkbdConfigSetStringLenMax(&k, max); if (num) swkbdConfigSetType(&k, SwkbdType_NumPad);
    Result r = swkbdShow(&k, out, sizeof out); swkbdClose(&k); return R_SUCCEEDED(r) ? out : "\x01"; // \x01 = cancelado
#else
    const char* e = getenv("ST_KBD"); return e ? e : init;
#endif
}
static bool cancelled(const string& s) { return s == "\x01"; }

// ---------- ações ----------
static void doPush(const Item& i) { string e = i.emu, k = i.key; run("Enviando o save", [=] { eng->push(e, k); }, [] { toast("Save enviado para o cofre"); }); }
static void doPull(const Item& i, const string& rev = "") { string e = i.emu, k = i.key; run("Baixando o save", [=] { eng->pull(e, k, rev); }, [rev] { history = false; toast(rev.empty() ? "Save baixado. Pode jogar!" : "Versão restaurada"); }); }
static void confirm(const string& t, const string& s, const string& ok, function<void()> f) { if (!eng->cfg.confirm) return f(); ask(t, s, {{ok, f}, {"Cancelar", [] {}}}); }
static void syncAll() { auto r = std::make_shared<core::Result>(); run("Sincronizando", [r] { *r = eng->syncAll(); }, [r] { string s; auto add = [&](int n, const char* a, const char* b) { if (n) s += (s.empty() ? "" : ", ") + tr(to_string(n) + (n == 1 ? a : b)); }; add(r->sent, " enviado", " enviados"); add(r->received, " baixado", " baixados"); add(r->conflicts, " precisa da sua escolha", " precisam da sua escolha"); for (auto& e : r->errors) toast(e, true); toast(s.empty() ? r->errors.empty() ? "Tudo já estava em dia" : "" : raw(s)); }); }
static bool easyLogin = false; // há cadastro do Google no cartão: o botão já leva direto ao login
static void openSettings(); static void pageEmulators(); static void pageConnect();
static void primary(const Item& i) {
    if (!i.here) return pageEmulators(); string cloud = i.revs.empty() ? "" : i.revs[0].device;
    switch (i.state) {
    case core::Synced: history = true; rsel = 0; break;
    case core::LocalNewer: case core::LocalOnly: doPush(i); break;
    case core::CloudOnly: doPull(i); break;
    case core::CloudNewer: confirm("Baixar o save do cofre?", "Ele substitui o save deste Switch. O atual continua no histórico.", "Baixar", [i] { doPull(i); }); break;
    case core::Conflict: ask("Os dois lados mudaram", "Escolha qual save continua. O outro fica guardado no histórico, nada se perde.", {{"Continuar com o do Switch, " + ago(i.localAt), [i] { doPush(i); }}, {"Continuar com o do cofre (" + cloud + "), " + ago(i.revs[0].savedAt), [i] { doPull(i); }}, {"Decidir depois", [] {}}});
    }
}

// ---------- idioma ----------
static void applyLang() {
    string l = eng->cfg.lang;
#ifdef __SWITCH__
    if (l.empty()) { u64 c = 0; l = "en"; if (R_SUCCEEDED(setInitialize())) { if (R_SUCCEEDED(setGetSystemLanguage(&c)) && !strncmp((const char*)&c, "pt", 2)) l = "pt"; setExit(); } } // segue o idioma do console
#endif
    lang::english = l == "en"; lang::memo.clear();
}
static void nextLang() { eng->cfg.lang = lang::english ? "pt" : "en"; applyLang(); try { eng->saveConfig(); } catch (const Error& e) { toast(e.what(), true); } }
static void drawFlag(float x, float y, float h) { // Brasil ou Estados Unidos, conforme o idioma em uso
    float w = h * 1.5f; if (!lang::english) { box(x, y, w, h, h * .16f, hex(0x1f9d55)); shape({{x + w / 2, y + h * .12f}, {x + w * .91f, y + h / 2}, {x + w / 2, y + h * .88f}, {x + w * .09f, y + h / 2}}, hex(0xffd23f), hex(0xffd23f)); disc(x + w / 2, y + h / 2, h * .215f, hex(0x24478f), hex(0x24478f)); box(x + w / 2 - h * .2f, y + h * .47f, h * .4f, h * .055f, h * .02f, hex(0xffffff)); return; }
    box(x, y, w, h, h * .16f, hex(0xffffff)); for (int k = 0; k < 7; k++) { float q = y + h * k * 2 / 13; box(x, q, w, h / 13, k == 0 || k == 6 ? h * .07f : 0, hex(0xc8394b)); } box(x, y, w * .44f, h * .54f, h * .12f, hex(0x2c437c)); for (int a = 0; a < 3; a++) for (int b = 0; b < 4 - a % 2; b++) disc(x + w * (.06f + .105f * b + (a % 2) * .05f), y + h * (.11f + .16f * a), h * .032f, hex(0xffffff), hex(0xffffff));
}

// ---------- música de fundo ----------
static struct { SDL_AudioDeviceID dev = 0; Uint8* buf = nullptr; Uint32 len = 0, pos = 0; std::atomic<float> goal{0}; float vol = 0; int rate = 32000; } song;
static void songFill(void*, Uint8* o, int n) {
    auto d = (Sint16*)o; auto s = (const Sint16*)song.buf; n /= 4; Uint32 all = song.len / 4; float g = song.goal, step = 1.f / (song.rate * 1.2f); // entra e sai aos poucos
    for (int i = 0; i < n; i++) { song.vol += std::max(-step, std::min(step, g - song.vol)); d[i * 2] = s[song.pos * 2] * song.vol; d[i * 2 + 1] = s[song.pos * 2 + 1] * song.vol; if (++song.pos >= all) song.pos = 0; }
}
static void songLevel() { song.goal = eng->cfg.music ? powf(eng->cfg.volume / 100.f, 1.7f) : 0; }
static void songStart() { // sem áudio disponível, o programa segue em silêncio
    SDL_AudioSpec w{}, want{}; if (SDL_InitSubSystem(SDL_INIT_AUDIO) || !SDL_LoadWAV((fontDir + "musica.wav").c_str(), &w, &song.buf, &song.len)) return;
    if (w.format != AUDIO_S16LSB || w.channels != 2 || song.len < 4) return; want.freq = song.rate = w.freq; want.format = AUDIO_S16LSB; want.channels = 2; want.samples = 2048; want.callback = songFill; song.dev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0); songLevel(); if (song.dev) SDL_PauseAudioDevice(song.dev, 0);
}
static void songStop() { if (song.dev) SDL_CloseAudioDevice(song.dev); song.dev = 0; if (song.buf) SDL_FreeWAV(song.buf); song.buf = nullptr; }

struct Row { string label, value; function<void()> f; bool flag = false; }; struct Page { string title, text; vector<Row> rows; string xLabel; function<void()> x; };
struct Level { function<Page()> build; Page p; int sel = 0; Anim y, sc; }; static vector<Level> pages; static bool dirty = false;

// ---------- trocar a capa ----------
struct Picker { bool on = false, tall = true, dead = false; string id, title; vector<std::pair<int64_t, string>> games; size_t game = 0; vector<string> urls; std::map<string, string> file; int sel = 0, page = 0; }; static Picker pk;
static int perRow() { return pk.tall ? 6 : 4; } static int perPage() { return pk.tall ? 12 : 12; } static int onPage() { return std::max(0, std::min(perPage(), (int)pk.urls.size() - pk.page * perPage())); }
static void pickPage(bool reloadList) { // busca a lista do jogo, se preciso, e baixa as miniaturas da página
    auto urls = std::make_shared<vector<string>>(pk.urls); auto files = std::make_shared<std::map<string, string>>(pk.file); int64_t g = pk.games[pk.game].first; bool tall = pk.tall; int page = pk.page; stopJob = false;
    run("Buscando capas", [=] { if (reloadList) *urls = eng->coverChoices(g, tall); size_t a = page * perPage(), b = std::min(urls->size(), a + perPage()); string last;
        for (size_t k = a; k < b && !stopJob; k++) { { std::lock_guard<std::mutex> l(pm); progressText = "Baixando opções, " + to_string(k - a + 1) + " de " + to_string(b - a); } if (files->count((*urls)[k])) continue; try { string f = eng->coverOption((*urls)[k]); if (!f.empty()) (*files)[(*urls)[k]] = f; } catch (const Error& e) { last = e.what(); } }
        if (files->empty() && !last.empty()) throw Error(last); }, [=] { pk.urls = *urls; pk.file = *files; pk.sel = 0; }, true); canStop = true;
}
static void pickSearch(const string& q) {
    auto g = std::make_shared<vector<std::pair<int64_t, string>>>(); run("Buscando o jogo", [=] { *g = eng->searchCovers(q); }, [=] { if (g->empty()) return toast("Nada encontrado. Tente o nome em inglês.", true); int b = core::bestGame(q, *g); pk.games = *g; pk.game = b < 0 ? 0 : b; pk.urls.clear(); pk.page = pk.sel = 0; pk.on = true; pickPage(true); }, true);
}
static void pickClose() { pk = {}; dropImages(); try { eng->clearOptions(); } catch (const Error&) {} }
static void openPicker(const Item& i) {
    if (!eng->hasCovers()) return ask("Falta conectar o SteamGridDB", "No PC, abra Ajustes, Capas, e cole a chave gratuita do site. Ela chega a este Switch pelo cofre; depois atualize com ZR.", {{"Entendi", [] {}}});
    pk = {}; pk.tall = eng->cfg.thumb != "h"; pk.id = i.id(); pk.title = i.title; string q = eng->coverName(pk.id); if (q.empty()) q = core::coverQuery(i.title);
    if (q.empty()) { q = keyboard("Nome do jogo", "", 80); if (cancelled(q) || q.empty()) return; } pickSearch(q);
}
static void pickDone(const string& msg) { pickClose(); toast(eng->cfg.thumb == "save" ? "Capa guardada. Para ver, mude Miniaturas nos ajustes." : msg); }
static void pickUse(int k) {
    size_t n = pk.page * perPage() + k; if (n >= pk.urls.size()) return; string id = pk.id, u = pk.urls[n]; auto g = pk.games[pk.game]; bool tall = pk.tall;
    run("Guardando a capa", [=] { eng->pickCover(id, g.first, g.second, tall, u); }, [] { pickDone("Capa trocada"); });
}
static void drawPicker() {
    SDL_SetRenderDrawColor(R, T->deep.r, T->deep.g, T->deep.b, 170); SDL_RenderFillRect(R, nullptr); box(36, 22, 1208, 626, 38, mix(T->mid, T->sheet, .55f), T->sheet); string g = pk.games.empty() ? "" : pk.games[pk.game].second;
    text("Escolher capa", 72, 40, 28, T->ink, Display); text(raw(g), 1208, 42, 20, T->ink, Bold, 1, 620); int pgs = std::max<int>(1, (pk.urls.size() + perPage() - 1) / perPage()); string s = pk.games.size() > 1 ? tr("Jogo " + to_string(pk.game + 1) + " de " + to_string(pk.games.size())) : ""; if (pgs > 1) s += (s.empty() ? "" : ", ") + tr("página " + to_string(pk.page + 1) + " de " + to_string(pgs)); text(raw(s), 1208, 70, 16, T->soft, Text, 1);
    text(pk.tall ? "Em pé" : "Deitada", 72, 76, 17, T->soft); int n = onPage(), c = perRow(); float h = pk.tall ? 246 : 152, w = pk.tall ? 164 : h * 460 / 215, gx = (1136 - c * w) / (c - 1), gy = pk.tall ? 18 : 22, y0 = 112; if (!pk.tall) { w = 268; h = w * 215 / 460; gx = (1136 - c * w) / (c - 1); gy = 40; y0 = 126; }
    if (!n && !job) text("Sem capas neste formato.", 640, 330, 22, T->soft, Text, .5f);
    for (int k = 0; k < n; k++) { float x = 72 + (k % c) * (w + gx), y = y0 + (k / c) * (h + gy); if (k == pk.sel) box(x - 7, y - 7, w + 14, h + 14, 21, T->neu, T->neu2); auto o = rr(x, y, w, h, 15); auto f = pk.file.find(pk.urls[pk.page * perPage() + k]); auto t = f == pk.file.end() ? nullptr : image(f->second);
        if (t) { int iw = 1, ih = 1; SDL_QueryTexture(t, nullptr, nullptr, &iw, &ih); float q = (float)iw / ih / (w / h); uvS = q > 1 ? P{1 / q, 1} : P{1, q}; shape(o, hex(0xffffff), hex(0xffffff), .8f, t); uvS = {1, 1}; } else shape(o, T->calm2, T->g2); hit(x, y, w, h, [k] { if (pk.sel == k) pickUse(k); else pk.sel = k; }); }
}
static void pickInput() {
    int n = onPage(), c = perRow(); auto flip = [](int d) { int pgs = std::max<int>(1, (pk.urls.size() + perPage() - 1) / perPage()); if (pgs < 2) return; pk.page = (pk.page + d + pgs) % pgs; pk.sel = 0; pickPage(false); };
    if (keys & (B | PLUS)) return pickClose(); if (n) { if (keys & RIGHT && pk.sel + 1 < n) pk.sel++; if (keys & LEFT && pk.sel) pk.sel--; if (keys & DOWN && pk.sel + c < n) pk.sel += c; if (keys & UP && pk.sel >= c) pk.sel -= c; }
    if (keys & A && n) pickUse(pk.sel); else if (keys & X) { pk.tall = !pk.tall; pk.urls.clear(); pk.page = pk.sel = 0; pickPage(true); }
    else if (keys & Y) { string q = keyboard("Nome do jogo", pk.games.empty() ? pk.title : pk.games[pk.game].second, 80); if (!cancelled(q) && !q.empty()) pickSearch(q); }
    else if (keys & (L | RR) && pk.games.size() > 1) { pk.game = (pk.game + (keys & RR ? 1 : pk.games.size() - 1)) % pk.games.size(); pk.urls.clear(); pk.page = pk.sel = 0; pickPage(true); }
    else if (keys & ZR) flip(1); else if (keys & ZL) flip(-1);
    else if (keys & MINUS) { string id = pk.id; run("Guardando a capa", [=] { eng->dropCover(id); }, [] { pickClose(); toast("Usando a imagem do save"); }); }
}

// ---------- atualização ----------
static string nroPath; static bool relaunch = false; static struct { SDL_Thread* th = nullptr; std::atomic<int> st{0}; core::Update u; } upd; // st: 0 não buscou, 1 buscando, 2 há versão nova, 3 resolvido
static void offerUpdate(const core::Update& u) {
    string n; auto i = u.notes.find(lang::english ? "en" : "pt"); if (i != u.notes.end()) n = i->second; if (n.size() > 420) { n.resize(420); while (!n.empty() && (n.back() & 0xC0) == 0x80) n.pop_back(); if (!n.empty() && (unsigned char)n.back() >= 0xC0) n.pop_back(); n += "..."; } // sem cortar um acento no meio
    ask("Versão " + u.version + " disponível", "Você tem a " VERSION ". O programa baixa a nova do GitHub, troca e reabre. Seus saves e ajustes não mudam." + (n.empty() ? "" : "\n" + n), {{"Atualizar agora", [u] {
        run("Baixando a atualização", [u] { int last = -1; core::downloadUpdate(u, nroPath, [&](int p) { if (p != last) { last = p; std::lock_guard<std::mutex> g(pm); progressText = "Baixando a atualização, " + to_string(p) + "%"; } }); }, [] { relaunch = quitting = true; }, true); }}, {"Agora não", [] {}}});
}
static void lookUpdate() { auto u = std::make_shared<core::Update>(); run("Buscando atualização", [u] { *u = core::latestUpdate(); }, [u] { if (core::newer(u->version, VERSION)) offerUpdate(*u); else toast("Você já tem a versão mais nova"); }, true); }
static void pollUpdate() { // uma vez por abertura, depois que a lista carregou; sem internet, fica quieto
    if (upd.st == 0 && !job && (loaded || !eng->cfg.connected()) && now > 1) { if (!eng->cfg.updates) { upd.st = 3; return; } upd.st = 1; upd.th = SDL_CreateThreadWithStackSize([](void*) -> int { try { upd.u = core::latestUpdate(); upd.st = core::newer(upd.u.version, VERSION) ? 2 : 3; } catch (...) { upd.st = 3; } return 0; }, "versao", 512 << 10, nullptr); if (!upd.th) upd.st = 3; }
    if (upd.st == 2 && !job && modals.empty() && pages.empty() && !pk.on && !history) { upd.st = 3; offerUpdate(upd.u); }
}

// ---------- páginas de ajustes ----------
static void open(function<Page()> b) { Level l; l.build = b; l.p = b(); pages.push_back(std::move(l)); }
static void rebuild() { for (auto& l : pages) { l.p = l.build(); l.sel = std::max(0, std::min(l.sel, (int)l.p.rows.size() - 1)); } }
static void back(int n = 1) { while (n-- && !pages.empty()) pages.pop_back(); rebuild(); if (pages.empty() && dirty) { dirty = false; if (eng->cfg.connected()) reload(); } }
static void saved(bool d = false) { try { eng->saveConfig(); } catch (const Error& e) { toast(e.what(), true); } dirty |= d; rebuild(); }
static string onOff(bool b) { return b ? "Ligado" : "Desligado"; }

static void connected();
static void connected() { pages.clear(); dirty = coversTried = loaded = false; failure.clear(); model = {}; refilter(); reload(); }
// ---------- login do Google: mostra um código, a pessoa autoriza no celular ----------
struct Login { std::atomic<bool> show{false}, cancel{false}; string code, url; }; static Login login;
static void googleLogin(string id, string secret) {
    login.show = login.cancel = false; auto tk = std::make_shared<string>();
    run("Falando com o Google", [=] {
        auto d = core::googleStart(id); { std::lock_guard<std::mutex> g(pm); login.code = d.code; login.url = d.url; } login.show = true; int wait = d.interval; int64_t end = core::nowMs() + d.expires * 1000LL;
        try { while (tk->empty()) { for (int k = 0; k < wait * 10; k++) { if (login.cancel) throw Error("Login cancelado"); SDL_Delay(100); } if (core::nowMs() > end) throw Error("o código venceu; tente de novo"); bool slow = false; *tk = core::googlePoll(id, secret, d.device, slow); if (slow) wait += 5; } } catch (...) { login.show = false; throw; }
        login.show = false; { std::lock_guard<std::mutex> g(pm); progressText = "Conectando ao Drive"; } auto c = eng->cfg; c.mode = "gdrive"; c.gId = id; c.gSecret = secret; c.gRefresh = *tk; remove((eng->dir + "/gdrive.json").c_str()); core::Engine t(eng->dir); t.cfg = c; t.testConnection();
    }, [=] { auto& c = eng->cfg; c.mode = "gdrive"; c.gId = id; c.gSecret = secret; c.gRefresh = *tk; try { eng->saveConfig(); } catch (const Error& e) { return toast(e.what(), true); } toast("Google Drive conectado"); connected(); }, true);
}
static void tryConnect(core::Config c, const string& ok) {
// Testa com um motor à parte: a configuração em uso só muda se a conexão der certo.
    run("Conectando", [c] { core::Engine t(eng->dir); t.cfg = c; t.testConnection(); }, [c, ok] { eng->cfg = c; try { eng->saveConfig(); } catch (const Error& e) { return toast(e.what(), true); } toast(ok); connected(); }, true);
}
static void askCode(const string& url, const string& name) { string c = keyboard("Código mostrado no programa do PC", "", 9, true); if (cancelled(c) || c.empty()) return; string d; for (char x : c) if (isdigit((unsigned char)x)) d += x; auto n = eng->cfg; n.mode = "pc"; n.url = url; n.user = ""; n.pass = d;
    auto id = std::make_shared<string>(), sec = std::make_shared<string>(); auto g = std::make_shared<bool>(false); // o PC diz se o cofre está no Drive ou numa pasta dele
    run("Falando com o PC", [=] { *g = core::Engine::googleFromPc(url, d, *id, *sec); }, [=] { if (*g) googleLogin(*id, *sec); else tryConnect(n, "Conectado a " + name); }, true); }
static void findPc() {
    auto f = std::make_shared<vector<core::Found>>(); run("Procurando na rede", [f] { *f = core::Engine::discover(); }, [f] { if (f->empty()) return ask("Não achei o PC", "Confira se o SaveTide está aberto no computador, se os dois estão no mesmo Wi-Fi e se o firewall do Windows permitiu o programa em redes privadas.", {{"Entendi", [] {}}}); vector<Opt> o; for (auto& x : *f) o.push_back({x.name + "  (" + x.host + ")", [x] { askCode("http://" + x.host + ":" + to_string(x.port), x.name); }}); o.push_back({"Cancelar", [] {}}); ask("Qual é o seu PC?", "Depois digite o código que aparece nele, em Ajustes, Dispositivos.", o); }, true);
}
static bool googleFile(string& id, string& sec) { // google.json que acompanha o app, ou o arquivo baixado do Google
    try { for (auto& e : core::listDir(eng->dir)) if (e.name == "google.json" || (e.name.rfind("client_secret", 0) == 0 && e.name.size() > 5 && e.name.substr(e.name.size() - 5) == ".json")) { auto b = core::readFile(eng->dir + "/" + e.name); if (core::googleFromJson(string(b.begin(), b.end()), id, sec)) return true; } } catch (const Error&) {} return false;
}
static void googleConnect() { // cadastro: do arquivo no cartão, já salvo, ou vindo do PC
    string id, sec; if (googleFile(id, sec)) return googleLogin(id, sec); if (!eng->cfg.gId.empty()) return googleLogin(eng->cfg.gId, eng->cfg.gSecret);
    ask("Falta o ID do Google", "Configure o Google Drive no SaveTide do PC primeiro; o Switch copia de lá. Sem PC por perto, baixe o arquivo .json do cliente no Google Cloud e ponha em /switch/savetide/google.json.", {{"Pegar do meu PC", findPc}, {"Cancelar", [] {}}});
}
static Page connectPage() {
    Page p{"Conectar", "O Switch precisa saber onde fica o cofre com os seus saves.", {}, "", {}}; auto& c = eng->cfg; if (c.connected()) p.text = c.mode == "gdrive" ? "Agora: seu Google Drive, pasta SaveTide." : "Agora: " + c.url;
    p.rows.push_back({"Google Drive", "Recomendado, não depende do PC", googleConnect}); p.rows.push_back({"Procurar meu PC", "Pelo Wi-Fi", findPc});
    p.rows.push_back({"Digitar o endereço do PC", "", [] { string a = keyboard("Endereço do PC, ex.: 192.168.0.10:8787", "192.168.", 40); if (cancelled(a) || a.empty()) return; if (a.find(':') == string::npos) a += ":8787"; askCode("http://" + a, a); }});
    p.rows.push_back({"Outra nuvem (WebDAV)", "Koofr, Nextcloud, NAS", [] { string u = keyboard("Endereço WebDAV", eng->cfg.mode == "webdav" ? eng->cfg.url : "https://app.koofr.net/dav/Koofr/SaveTide", 200); if (cancelled(u) || u.empty()) return; if (u.find("://") == string::npos) u = "https://" + u; string n = keyboard("Usuário ou e-mail", eng->cfg.user, 120); if (cancelled(n)) return; string s = keyboard("Senha de aplicativo", "", 120); if (cancelled(s)) return; auto c = eng->cfg; c.mode = "webdav"; c.url = u; c.user = n; c.pass = s; tryConnect(c, "Nuvem conectada"); }});
    return p;
}
static void pageConnect() { open(connectPage); }

static void pickFolder(const string& title, string start, function<void(string)> f) {
    auto cur = std::make_shared<string>(core::isDir(start) ? start : core::sdRoot); auto depth = pages.size();
    open([=] { Page p{title, *cur == core::sdRoot ? "Cartão SD" : cur->substr(core::sdRoot.size()), {}, "Usar esta pasta", [=] { if (*cur == core::sdRoot) return toast("Escolha uma pasta, não o cartão inteiro", true); string c = *cur; while (pages.size() > depth) pages.pop_back(); f(c); }}; int files = 0;
        if (*cur != core::sdRoot) p.rows.push_back({"Voltar um nível", "", [=] { auto i = cur->rfind('/'); *cur = cur->substr(0, i); if (cur->size() < core::sdRoot.size()) *cur = core::sdRoot; pages.back().sel = 0; rebuild(); }});
        try { for (auto& e : core::listDir(*cur)) if (e.dir) p.rows.push_back({raw(e.name), "", [=] { *cur += "/" + e.name; pages.back().sel = 0; rebuild(); }}); else files++; } catch (const Error& e) { p.text = e.what(); } p.text += "  (" + to_string(files) + (files == 1 ? " arquivo aqui)" : " arquivos aqui)"); return p; });
}
static void addEmu(const string& id, const string& name, const string& kind, const string& path) { for (auto& e : eng->cfg.emus) if (e.id == id) { e.path = path; e.enabled = true; return; } eng->cfg.emus.push_back({id, name, kind, path, true}); }
static string shortPath(const string& p) { return p.compare(0, core::sdRoot.size(), core::sdRoot) ? p : p.substr(core::sdRoot.size()); }
static void chooseFor(const string& id, const string& name, const string& kind) {
    core::Preset pr{id, name, kind, {}}; for (auto& p : core::presets()) if (p.id == id) pr = p; auto f = core::findFolders(pr); auto done = [=](string p) { addEmu(id, name, pr.kind, p); saved(true); toast(name + " configurado"); };
    if (f.empty()) return pickFolder("Pasta de saves do " + name, core::sdRoot, done);
    vector<Opt> o; for (auto& p : f) o.push_back({shortPath(p), [=] { done(p); }}); o.push_back({"Escolher outra pasta", [=] { pickFolder("Pasta de saves do " + name, core::sdRoot, done); }}); o.push_back({"Cancelar", [] {}}); ask("Onde o " + name + " guarda os saves?", "Encontrei no cartão:", o);
}
static Page emusPage() {
    Page p{"Emuladores", "Diga onde cada emulador guarda os saves neste cartão.", {}, "", {}}; std::set<string> have;
    for (size_t i = 0; i < eng->cfg.emus.size(); i++) { auto& e = eng->cfg.emus[i]; have.insert(e.id); p.rows.push_back({e.name, e.enabled ? shortPath(e.path) : "Pausado", [i] { open([i] { if (i >= eng->cfg.emus.size()) return Page{}; auto e = eng->cfg.emus[i]; return Page{e.name, shortPath(e.path), {{"Mudar a pasta", "", [e] { chooseFor(e.id, e.name, e.kind); }}, {e.enabled ? "Pausar" : "Ativar", "", [i] { eng->cfg.emus[i].enabled ^= true; saved(true); }}, {"Remover da lista", "Os saves ficam no cartão", [i] { eng->cfg.emus.erase(eng->cfg.emus.begin() + i); pages.pop_back(); saved(true); }}}, "", {}}; }); }}); }
    std::set<string> off; for (auto& i : model.items) if (!have.count(i.emu) && off.insert(i.emu).second) p.rows.push_back({emuName(i.emu), "Já tem saves no cofre. Escolher pasta", [e = i.emu] { auto k = model.emuKinds.find(e); chooseFor(e, emuName(e), k == model.emuKinds.end() ? "files" : k->second); }});
    for (auto& pr : core::presets()) if (!have.count(pr.id) && !off.count(pr.id)) p.rows.push_back({pr.name, "Adicionar", [pr] { chooseFor(pr.id, pr.name, pr.kind); }});
    p.rows.push_back({"Outro emulador", "Adicionar", [] { string n = keyboard("Nome do emulador (igual em todos os dispositivos)", "", 30); string id = core::slug(n); if (cancelled(n) || id.empty()) return; auto go = [=](string k) { chooseFor(id, n, k); }; ask("Como o " + n + " organiza os saves?", "Olhe a pasta de saves dele para decidir.", {{"Cada arquivo é um jogo", [=] { go("files"); }}, {"Cada subpasta é um jogo", [=] { go("folders"); }}, {"A pasta inteira é um save só", [=] { go("single"); }}, {"Cancelar", [] {}}}); }});
    return p;
}
static void pageEmulators() { open(emusPage); }
static Page settingsPage() {
    auto& c = eng->cfg; Page p{"Ajustes", "", {}, "", {}};
    p.rows = {{"Conexão", !c.connected() ? "Não conectado" : c.mode == "gdrive" ? "Google Drive" : c.mode == "pc" ? "Meu PC, pelo Wi-Fi" : "Nuvem WebDAV", pageConnect}, {"Emuladores", to_string(c.emus.size()), pageEmulators},
        {"Nome deste dispositivo", c.deviceName, [] { string n = keyboard("Nome deste dispositivo", eng->cfg.deviceName, 30); if (!cancelled(n) && !n.empty()) { eng->cfg.deviceName = n; saved(true); } }},
        {"Versões guardadas por jogo", c.keep ? to_string(c.keep) : "Todas", [] { static const int v[] = {5, 10, 20, 50, 0}; int i = 0; while (i < 4 && v[i] != eng->cfg.keep) i++; eng->cfg.keep = v[(i + 1) % 5]; saved(); }},
        {"Idioma", lang::english ? "\x02" "English" : "\x02" "Português", [] { nextLang(); rebuild(); }, true}, {"Tema", T->name, [] { T = T == &THEMES[3] ? THEMES : T + 1; eng->cfg.theme = T->id; saved(); }}, {"Miniaturas", c.thumb == "v" ? "Capa em pé" : c.thumb == "h" ? "Capa deitada" : "Imagem do save", [] { auto& t = eng->cfg.thumb; t = t == "v" ? "h" : t == "h" ? "save" : "v"; coversTried = false; saved(true); }}, {"Música", c.music ? "Ligada" : "Desligada", [] { eng->cfg.music ^= true; songLevel(); saved(); }}, {"Volume da música", to_string(c.volume) + "%", [] { int v = eng->cfg.volume / 10 * 10 + 10; eng->cfg.volume = v > 100 ? 10 : v; eng->cfg.music = true; songLevel(); saved(); }}, {"Movimento", onOff(c.motion), [] { eng->cfg.motion ^= true; saved(); }},
        {"Perguntar antes de trocar um save", onOff(c.confirm), [] { eng->cfg.confirm ^= true; saved(); }}, {"Sincronizar tudo ao abrir", onOff(c.syncOnOpen), [] { eng->cfg.syncOnOpen ^= true; saved(); }},
        {"Dispositivos neste cofre", to_string(model.devices.size()), [] { open([] { Page p{"Dispositivos neste cofre", "", {}, "", {}}; for (auto& d : model.devices) p.rows.push_back({d.name + (d.me ? " (este)" : ""), "Visto " + ago(d.updated) + ", " + to_string(d.sent) + (d.sent == 1 ? " envio" : " envios"), [] {}}); return p; }); }},
        {"Buscar atualização", "Versão " VERSION, lookUpdate}, {"Avisar quando houver versão nova", onOff(c.updates), [] { eng->cfg.updates ^= true; saved(); }},
        {"Ajuda", "", [] { ask("SaveTide " VERSION ", por Vencedo", "Terminou de jogar? Feche o emulador, abra o SaveTide e aperte X para sincronizar tudo.\nLaranja é o save mais recente; a corrente mostra para onde ele vai. Com Y você vê todas as versões e pode voltar no tempo.", {{"Fechar", [] {}}}); }}};
    return p;
}
static void openSettings() { open(settingsPage); }

// ---------- desenho ----------
static void background() {
    vector<SDL_Vertex> v{vx({0, 0}, T->mid), vx({1280, 0}, mix(T->mid, T->deep, .55f)), vx({1280, 720}, T->deep), vx({0, 720}, mix(T->mid, T->deep, .8f))}; tris(v, {0, 1, 2, 0, 2, 3}); float t = eng->cfg.motion ? now : 0;
    glow(120 + 70 * sinf(t * .09f), 20 + 40 * cosf(t * .07f), 620, T->g1, .55f); glow(1240 + 60 * cosf(t * .06f), 330 + 60 * sinf(t * .08f), 620, T->g2, .5f); glow(620 + 90 * sinf(t * .05f), 830, 520, T->g3, .34f);
}
// Miniatura com altura h; devolve a largura usada. Capa em pé ou deitada conforme o ajuste.
// Imagem de formato parecido preenche o espaço; muito diferente, aparece inteira sobre o fundo.
static float cover(const Item& i, float x, float y, float h, float r) {
    float w = model.tall ? h * 2 / 3 : h * 1.8f; auto c = rr(x, y, w, h, r); auto t = i.icon.empty() ? nullptr : image(i.icon);
    if (t) { int iw = 1, ih = 1; SDL_QueryTexture(t, nullptr, nullptr, &iw, &ih); float a = (float)iw / ih, b = w / h, k = a / b; if (k < 1.7f && k > .58f) { uvS = k > 1 ? P{1 / k, 1} : P{1, k}; shape(c, hex(0xffffff), hex(0xffffff), .8f, t); uvS = {1, 1}; return w; }
        shape(c, T->calm2, T->g2); float fw = k > 1 ? w : h * a, fh = k > 1 ? w / a : h; shape(rr(x + (w - fw) / 2, y + (h - fh) / 2, fw, fh, 2), hex(0xffffff), hex(0xffffff), .8f, t); return w; }
    shape(c, T->calm2, T->g2); string s = i.title; size_t n = 1; while (n < s.size() && (s[n] & 0xC0) == 0x80) n++; int fs = std::min(w, h) * .5f; text(raw(s.substr(0, n)), x + w / 2, y + h / 2 - fs * .62f, fs, hex(0xffffff), Display, .5f); return w;
}
static float hint(const char* b, const string& s, float x, function<void()> f) { float y = 668; float bw = width(b, 15, Bold) + 16; bw = std::max(bw, 28.f); box(x, y, bw, 28, 14, T->ink); text(raw(b), x + bw / 2, y + 4, 15, T->deep, Bold, .5f); float w = width(s, 17, Bold); text(s, x + bw + 8, y + 3, 17, T->ink, Bold); hit(x - 8, y - 12, bw + w + 24, 52, std::move(f)); return x + bw + w + 34; }
static void statusDot(core::State s, float x, float y) { if (s == core::Conflict) shape({{x, y - 6}, {x + 6, y}, {x, y + 6}, {x - 6, y}}, T->alert, T->alert); else if (s == core::Synced) disc(x, y, 4.8f, T->calm, T->calm); else disc(x, y, 4.8f, T->neu, T->neu2); }

static void drawTide(const Item& i) {
    const float RAD = 112, y = 300, xl = 592, xr = 1102; float t = eng->cfg.motion ? now : 1.3f; int dir = i.state == core::LocalNewer || i.state == core::LocalOnly ? 1 : i.state == core::CloudNewer || i.state == core::CloudOnly ? -1 : 0; bool conf = i.state == core::Conflict, hl = i.hasLocal, hr = !i.revs.empty();
    Col l1 = dir > 0 || conf ? T->neu : T->calm, l2 = dir > 0 || conf ? T->neu2 : T->calm2, r1 = dir < 0 || conf ? T->neu : T->calm, r2 = dir < 0 || conf ? T->neu2 : T->calm2;
    float a = xl + RAD * .72f, b = xr - RAD * .72f, Ln = b - a; vector<P> up, dn;
    if (!conf) { for (int k = 0; k <= 48; k++) { float u = k / 48.f, e = fabsf(u * 2 - 1), h = RAD * ((dir ? .07f : .2f) + (dir ? .5f : .38f) * powf(e, dir ? 5 : 3.2f)); up.push_back({a + Ln * u, y - h + sinf(u * 7 - t * 1.4f) * RAD * .035f}); dn.push_back({a + Ln * u, y + h + sinf(u * 6 - t * 1.1f) * RAD * .035f}); } ribbon(up, dn, hl ? l2 : fade(r1, 0), hr ? r1 : fade(l2, 0));
        if (dir) for (int k = 0; k < 3; k++) { float u = fmodf(t * .22f + k / 3.f, 1), s = sinf(u * PI); if (dir < 0) u = 1 - u; disc(a + Ln * u, y, RAD * .18f * s + 1, T->neu, T->neu); } }
    else for (int s : {1, -1}) { up.clear(); dn.clear(); float x0 = s > 0 ? a : b, reach = Ln * (.36f + .035f * sinf(t * 2 + s)); for (int k = 0; k <= 24; k++) { float u = k / 24.f, h = RAD * .5f * powf(1 - u, 2.2f); up.push_back({x0 + s * reach * u, y - h}); dn.push_back({x0 + s * reach * u, y + h}); } Col c = s > 0 ? l2 : r1; ribbon(up, dn, c, c); }
    auto pool = [&](float x, float ph, Col c1, Col c2, bool full, string name, string big, string s1, string s2) {
        if (full) { vector<P> o; for (int k = 0; k < 96; k++) { float q = k / 96.f * 2 * PI, r = RAD * (1 + .028f * sinf(3 * q + t * .9f + ph) + .02f * sinf(5 * q - t * .7f + ph)); o.push_back({x + cosf(q) * r, y + sinf(q) * r}); } shape(o, c1, c2); } else for (int k = 0; k < 44; k++) { float q = k / 44.f * 2 * PI + t * .05f; disc(x + cosf(q) * RAD, y + sinf(q) * RAD, 2, T->soft, T->soft); }
        Col c = full ? DARK : T->ink; text(name == "Cofre" ? name : raw(name), x, y - 52, 17, c, Bold, .5f, 170); text(big, x, y - 30, width(big, 27, Display) > 200 ? 23 : 27, c, Display, .5f); text(s1, x, y + 8, 15, c, Text, .5f, 205); text(s2, x, y + 28, 15, c, Text, .5f, 190); };
    pool(xl, 0, l1, l2, hl, eng->cfg.deviceName, hl ? ago(i.localAt) : "Vazio", hl ? when(i.localAt) : i.here ? "sem save deste jogo" : "emulador sem pasta", hl ? size(i.localSize) : "");
    pool(xr, 2, r1, r2, hr, "Cofre", hr ? ago(i.revs[0].savedAt) : "Vazio", hr ? when(i.revs[0].savedAt) : "nada enviado ainda", hr ? size(i.revs[0].size) : "");
}
static void drawStage(const Item& i) {
    { bool tl = model.tall; float x = 470 + cover(i, 450, tl ? 72 : 88, tl ? 108 : 69, tl ? 13 : 17); hit(450, 72, x - 470, 108, [i] { openPicker(i); }); text(raw(i.title), x, 88, 32, T->ink, Display, 0, 1234 - x); text(raw(emuName(i.emu) + ", " + i.key), x, 130, 17, T->soft, Text, 0, 1234 - x); } drawTide(i);
    string d = i.revs.empty() ? "" : i.revs[0].device, t, s, b; switch (i.state) {
    case core::Synced: t = "Tudo em dia"; s = "Este Switch e o cofre têm exatamente o mesmo save."; b = "Ver versões"; break;
    case core::LocalNewer: t = "O save deste Switch é o mais recente"; s = "Envie para o cofre e continue em outro dispositivo."; b = "Enviar para o cofre"; break;
    case core::CloudNewer: t = "O cofre tem um save mais recente"; s = "Enviado por " + d + ". Baixe para continuar de onde parou."; b = "Baixar do cofre"; break;
    case core::LocalOnly: t = "Este save só existe aqui"; s = "Envie para ter uma cópia segura."; b = "Enviar para o cofre"; break;
    case core::CloudOnly: t = "Este jogo ainda não está neste Switch"; s = i.here ? "Baixe para jogar aqui." : "Primeiro escolha a pasta de saves do " + emuName(i.emu) + "."; b = i.here ? "Baixar do cofre" : "Escolher pasta"; break;
    default: t = "Os dois lados mudaram"; s = "Você jogou aqui e em " + d + " sem sincronizar."; b = "Escolher qual continua"; }
    text(t, 847, 438, 27, T->ink, Display, .5f, 780); text(s, 847, 476, 19, T->soft, Text, .5f, 780); text(i.revs.empty() ? "Nenhuma transferência ainda" : "Última transferência: " + when(i.revs[0].createdAt) + ", por " + d, 847, 503, 17, T->soft, Text, .5f, 780);
    float w = width(b, 21, Bold) + 92, x = 847 - w / 2, pulse = eng->cfg.motion && i.state != core::Synced ? 1.5f * sinf(now * 2.4f) : 0; if (i.state == core::Synced) box(x, 552, w, 54, 27, T->veil2); else { shadow(x, 556, w, 62, 27, 22, hex(0x000a14, .3f)); box(x - pulse, 552 - pulse / 2, w + 2 * pulse, 54 + pulse, 28, T->neu, T->neu2); }
    Col c = i.state == core::Synced ? T->ink : T->onnew; disc(x + 34, 579, 15, c, c); text("A", x + 34, 568, 17, i.state == core::Synced ? T->deep : T->neu, Bold, .5f); text(b, x + 60, 565, 21, c, Bold); hit(x, 552, w, 54, [i] { primary(i); });
}
static Anim ry, rsc;
static void drawHistory(const Item& i) {
    bool tl = model.tall; float cx = 470 + cover(i, 450, tl ? 74 : 88, tl ? 82 : 56, tl ? 11 : 14); text(raw(i.title), cx, 84, 28, T->ink, Display, 0, 1234 - cx); text(to_string(i.revs.size()) + (i.revs.size() == 1 ? " versão guardada" : " versões guardadas"), cx, 120, 17, T->soft);
    const float top = 166, H = 70; float sc = rsc.to(std::max(0.f, (rsel - 5) * H)), hy = ry.to(rsel * H); SDL_Rect clip{(int)(440 * K), (int)((top - 6) * K), (int)(820 * K), (int)(490 * K)}; SDL_RenderSetClipRect(R, &clip); box(450, top + hy - sc, 794, H - 4, 22, T->veil2);
    size_t mx = 0, mn = 0; for (size_t k = 1; k < i.revs.size(); k++) { if (i.revs[k].savedAt > i.revs[mx].savedAt) mx = k; if (i.revs[k].savedAt <= i.revs[mn].savedAt) mn = k; } // empate: a lista já está em ordem
    for (size_t k = 0; k < i.revs.size(); k++) { auto& r = i.revs[k]; float y = top + k * H - sc; if (y < top - H || y > 660) continue; if (k + 1 < i.revs.size()) box(476.5f, y + 33, 3, H, 1.5f, T->calm2); disc(478, y + 33, 8.5f, k ? T->calm2 : T->neu, k ? T->calm2 : T->neu2);
        float x = 504 + text(when(r.savedAt), 504, y + 9, 20, T->ink, Bold) + 12; auto tag = [&](const string& s) { float w = width(s, 14, Bold) + 18; box(x, y + 12, w, 22, 11, T->veil2); text(s, x + w / 2, y + 14, 14, T->ink, Bold, .5f); x += w + 6; };
        if (!k) tag("atual"); if (i.revs.size() > 1 && k == mx) tag("mais recente"); else if (i.revs.size() > 1 && k == mn) tag("mais antiga"); if (r.here) tag("neste Switch"); if (r.mark.pinned) tag("fixada");
        string s = "De " + r.device + ", enviada em " + when(r.createdAt) + ", " + size(r.size); if (!r.restoredFrom.empty()) s += ". Restaurada"; if (r.autoBak) s += ". Guardada sozinha"; s = tr(s); if (!r.mark.note.empty()) s = r.mark.note + "  |  " + s; text(raw(s), 504, y + 37, 16, T->soft, Text, 0, 725); hit(450, y, 794, H, [k] { rsel = k; }); }
    SDL_RenderSetClipRect(R, nullptr);
}
static Anim ly, lsc;
static void drawList() {
    const float top = 88, H = 82; const int vis = 6; float sc = lsc.to(std::max(0.f, std::min((sel - 3) * H, ((float)shown.size() - vis - .7f) * H))), hy = ly.to(sel * H); SDL_Rect clip{0, (int)((top - 6) * K), (int)(440 * K), (int)(562 * K)}; SDL_RenderSetClipRect(R, &clip);
    box(28, top + hy - sc, 392, H - 6, 25, history ? T->veil : T->veil2);
    for (size_t k = 0; k < shown.size(); k++) { auto& i = model.items[shown[k]]; float y = top + k * H - sc; if (y < -H || y > 660) continue; bool tl = model.tall; float tx = 52 + cover(i, tl ? 42 : 38, y + (tl ? 5 : 9), tl ? 66 : 58, tl ? 10 : 15) + (tl ? 6 : 0); text(raw(i.title), tx, y + 13, 20, T->ink, Bold, 0, 408 - tx); statusDot(i.state, tx + 6, y + 52); text(SHORT[i.state], tx + 18, y + 41, 16, i.state == core::Conflict ? T->alert : T->soft, i.state == core::Conflict ? Bold : Text); hit(28, y, 392, H - 6, [k] { history = false; sel = k; selId = model.items[shown[k]].id(); }); }
    SDL_RenderSetClipRect(R, nullptr);
}
static void logo(float x, float y) { vector<P> o; for (int k = 0; k <= 24; k++) { float q = PI + PI * k / 24; o.push_back({x + 19 + cosf(q) * 19, y + 19 + sinf(q) * 19}); } shape(o, T->calm, T->calm); o.clear(); for (int k = 0; k <= 24; k++) { float q = PI * k / 24; o.push_back({x + 19 + cosf(q) * 17, y + 22 + sinf(q) * 15}); } shape(o, T->neu, T->neu2); text("SaveTide", x + 50, y - 1, 29, T->ink, Display); }
static Item* cur() { return shown.empty() ? nullptr : &model.items[shown[sel]]; }
static void nextFilter(int d) { vector<string> f{""}; for (auto& i : model.items) if (std::find(f.begin(), f.end(), i.emu) == f.end()) f.push_back(i.emu); int p = std::find(f.begin(), f.end(), emuFilter) - f.begin(); emuFilter = f[(p + d + f.size()) % f.size()]; history = false; refilter(); }
static Page* topPage() { return pages.empty() ? nullptr : &pages.back().p; }

static void drawPage() {
    auto& l = pages.back(); auto& p = l.p; SDL_SetRenderDrawColor(R, T->deep.r, T->deep.g, T->deep.b, 150); SDL_RenderFillRect(R, nullptr); shadow(180, 52, 920, 600, 40, 40, hex(0x000a14, .4f)); box(190, 46, 900, 594, 38, mix(T->mid, T->sheet, .55f), T->sheet);
    text(p.title, 232, 70, 31, T->ink, Display, 0, 800); float y = 116; if (!p.text.empty()) y = para(p.text, 232, y, 810, 18, T->soft) + 8; const float H = 54, bottom = 622; int vis = (bottom - y) / H; float sc = l.sc.to(std::max(0, l.sel - vis + 1) * H), hy = l.y.to(l.sel * H);
    SDL_Rect clip{(int)(200 * K), (int)((y - 2) * K), (int)(880 * K), (int)((bottom - y + 4) * K)}; SDL_RenderSetClipRect(R, &clip); if (!p.rows.empty()) box(216, y + hy - sc, 848, H - 4, 22, T->veil2);
    for (size_t k = 0; k < p.rows.size(); k++) { float q = y + k * H - sc; if (q < y - H || q > bottom) continue; auto& r = p.rows[k]; float w = width(r.value, 17); w = std::min(w, 470.f); text(r.label, 236, q + 10, 21, T->ink, Bold, 0, 800 - w); text(r.value, 1044, q + 13, 17, T->soft, Text, 1, 470); if (r.flag) drawFlag(1044 - w - 46, q + 14, 22); hit(216, q, 848, H - 4, [k] { if (pages.back().sel == (int)k) { auto f = pages.back().p.rows[k].f; f(); } else pages.back().sel = k; }); }
    SDL_RenderSetClipRect(R, nullptr);
}
static void drawModal() {
    auto& m = modals.back(); float e = eng->cfg.motion ? std::min(1.f, (now - m.born) * 5) : 1; e = 1 - (1 - e) * (1 - e); SDL_SetRenderDrawColor(R, T->deep.r, T->deep.g, T->deep.b, 170 * e); SDL_RenderFillRect(R, nullptr); auto ls = wrap(m.text, 600, 19); float h = 100 + ls.size() * 27 + m.o.size() * 60, y = 360 - h / 2 + (1 - e) * 22; alpha = e;
    shadow(296, y + 4, 688, h + 22, 38, 40, hex(0x000a14, .45f)); box(306, y, 668, h, 36, mix(T->mid, T->sheet, .5f), T->sheet); text(m.title, 340, y + 24, 27, T->ink, Display, 0, 600); float q = para(m.text, 340, y + 64, 600, 19, T->soft) + 12;
    for (size_t k = 0; k < m.o.size(); k++) { bool on = (int)k == m.sel; if (on) box(330, q, 620, 52, 26, T->neu, T->neu2); else box(330, q, 620, 52, 26, T->veil); text(m.o[k].label, 640, q + 12, 20, on ? T->onnew : T->ink, Bold, .5f, 590); hit(330, q, 620, 52, [k] { auto f = modals.back().o[k].f; modals.pop_back(); f(); }); q += 60; } alpha = 1;
}
static void drawToasts() {
    for (auto i = toasts.begin(); i != toasts.end();) if (i->until < now) i = toasts.erase(i); else ++i; float y = 18;
    for (auto& t : toasts) { auto ls = wrap(t.s, 640, 19, Bold); float w = 0; for (auto& l : ls) w = std::max(w, width(raw(l), 19, Bold)); float h = ls.size() * 27 + 20; alpha = std::min(1.f, (t.until - now) * 4); shadow(640 - w / 2 - 32, y, w + 64, h + 12, 23, 20, hex(0x000a14, .35f)); box(640 - w / 2 - 26, y, w + 52, h, 23, t.bad ? T->alert : T->ink); float q = y + 9; for (auto& l : ls) { text(raw(l), 640, q, 19, !t.bad ? T->deep : T == &THEMES[3] ? hex(0xffffff) : hex(0x3b0a14), Bold, .5f); q += 27; } alpha = 1; y += h + 8; }
}
static void drawBusy() { string s; { std::lock_guard<std::mutex> g(pm); s = progressText; } if (canStop) s += stopJob ? "  (parando)" : "  (B para)"; float w = width(s, 21, Bold) + 130; shadow(640 - w / 2 - 8, 318, w + 16, 96, 40, 34, hex(0x000a14, .5f)); box(640 - w / 2, 318, w, 80, 40, mix(T->mid, T->sheet, .5f), T->sheet); for (int k = 0; k < 3; k++) { float b = sinf(now * 5 - k * .8f); disc(640 - w / 2 + 36 + k * 17, 358 + b * 8, 6 + b, T->neu, T->neu2); } text(s, 640 - w / 2 + 98, 344, 21, T->ink, Bold); }

static void drawLogin() {
    string c, u; { std::lock_guard<std::mutex> g(pm); c = login.code; u = login.url; } auto i = u.find("://"); if (i != string::npos) u = u.substr(i + 3); if (u.rfind("www.", 0) == 0) u = u.substr(4);
    SDL_SetRenderDrawColor(R, T->deep.r, T->deep.g, T->deep.b, 170); SDL_RenderFillRect(R, nullptr); shadow(296, 150, 688, 420, 38, 40, hex(0x000a14, .45f)); box(306, 146, 668, 400, 36, mix(T->mid, T->sheet, .5f), T->sheet);
    text("Entre com o Google", 640, 176, 29, T->ink, Display, .5f); text("No celular ou no PC, abra", 640, 228, 19, T->soft, Text, .5f); text(u, 640, 256, 30, T->neu, Display, .5f); text("e digite este código", 640, 308, 19, T->soft, Text, .5f);
    float w = width(c, 46, Display) + 70; box(640 - w / 2, 342, w, 78, 30, T->neu, T->neu2); text(c, 640, 352, 46, T->onnew, Display, .5f); for (int k = 0; k < 3; k++) disc(538 + k * 15, 462 + sinf(now * 5 - k * .8f) * 5, 4.5f, T->neu, T->neu2); text("Esperando a autorização", 584, 450, 18, T->soft); hint("B", "Cancelar", 590, [] { login.cancel = true; });
}
static void draw() {
    hits.clear(); background(); logo(36, 24); Item* i = cur(); auto h = [](int k) { return [k] { keys |= k; }; };
    if (eng->cfg.connected()) { string s = model.devices.size() > 1 ? model.devices[1].name : ""; int64_t u = 0; for (auto& d : model.devices) if (!d.me && d.updated > u) { u = d.updated; s = d.name + ": " + ago(u); } text(s, 1244, 32, 17, T->soft, Bold, 1); }
    if (!emuFilter.empty()) text(emuName(emuFilter), 420, 32, 17, T->neu, Bold, 1);
    if (!eng->cfg.connected()) { drawFlag(1208, 26, 24); text("Y", 1182, 26, 17, T->soft, Bold); text(lang::english ? "\x02" "English" : "\x02" "Português", 1172, 26, 17, T->soft, Bold, 1); hit(1030, 10, 240, 56, h(Y)); text("Bem-vindo", 640, 236, 40, T->ink, Display, .5f); para("Conecte este Switch ao seu Google Drive. Seus saves passam a ir e voltar entre todos os seus dispositivos.", 640, 300, 620, 21, T->soft, Text, .5f); string b = easyLogin ? "Entrar com o Google" : "Conectar"; float w = width(b, 22, Bold) + 96; box(640 - w / 2, 410, w, 56, 28, T->neu, T->neu2); disc(640 - w / 2 + 34, 438, 15, T->onnew, T->onnew); text("A", 640 - w / 2 + 34, 427, 17, T->neu, Bold, .5f); text(b, 640 - w / 2 + 60, 424, 22, T->onnew, Bold); hit(640 - w / 2, 410, w, 56, h(A)); }
    else if (!failure.empty()) { text("Não consegui abrir o cofre", 640, 250, 32, T->ink, Display, .5f); para(failure, 640, 306, 660, 20, T->soft, Text, .5f); }
    else if (loaded && model.items.empty()) { text("Nenhum save por aqui ainda", 640, 250, 32, T->ink, Display, .5f); para(eng->cfg.emus.empty() ? "Aperte A para escolher onde seus emuladores guardam os saves." : "Confira as pastas dos emuladores nos ajustes, ou envie um save pelo PC.", 640, 306, 620, 20, T->soft, Text, .5f); }
    else if (i) { drawList(); if (history) drawHistory(*i); else drawStage(*i); }
    if (!model.emuErrors.empty() && !history && pages.empty()) text(raw(emuName(model.emuErrors.begin()->first) + ": " + tr(model.emuErrors.begin()->second)), 847, 620, 16, T->alert, Bold, .5f, 780);
    if (pk.on) { hits.clear(); drawPicker(); } if (!pages.empty()) drawPage();
    float x = 40; if (!modals.empty()) ; else if (!pages.empty()) { x = hint("A", "Escolher", x, h(A)); if (!topPage()->xLabel.empty()) x = hint("X", topPage()->xLabel, x, h(X)); hint("B", "Voltar", x, h(B)); }
    else if (pk.on) { x = hint("A", "Usar", x, h(A)); x = hint("X", pk.tall ? "Deitada" : "Em pé", x, h(X)); x = hint("Y", "Buscar", x, h(Y)); if (pk.games.size() > 1) x = hint("L R", "Outro jogo", x, h(RR)); if ((int)pk.urls.size() > perPage()) x = hint("ZR", "Mais", x, h(ZR)); x = hint("−", "Imagem do save", x, h(MINUS)); hint("B", "Voltar", x, h(B)); }
    else if (!failure.empty()) { x = hint("A", "Tentar de novo", x, h(A)); x = hint("−", "Ajustes", x, h(MINUS)); hint("+", "Sair", x, h(PLUS)); }
    else if (history) { x = hint("A", "Restaurar", x, h(A)); x = hint("X", "Fixar ou soltar", x, h(X)); x = hint("Y", "Anotar", x, h(Y)); x = hint("−", "Apagar", x, h(MINUS)); hint("B", "Voltar", x, h(B)); }
    else { if (!eng->cfg.connected() && easyLogin) x = hint("X", "Outras formas", x, h(X)); if (i) { x = hint("X", "Sincronizar tudo", x, h(X)); x = hint("Y", "Versões", x, h(Y)); x = hint("ZL", "Capa", x, h(ZL)); x = hint("ZR", "Atualizar", x, h(ZR)); if (model.emuNames.size() && eng->cfg.emus.size() > 1) x = hint("L R", "Emulador", x, h(RR)); } x = hint("−", "Ajustes", x, h(MINUS)); hint("+", "Sair", x, h(PLUS)); }
    if (!modals.empty()) { hits.clear(); drawModal(); } if (job) { hits.clear(); if (login.show) drawLogin(); else drawBusy(); } drawToasts();
}

static void input() {
    if (job && login.show && keys & B) login.cancel = true; if (job && canStop && keys & B) stopJob = true; if (job && !login.show) return; if (tapped) for (int k = hits.size() - 1; k >= 0; k--) { auto& q = hits[k]; if (tap.x >= q.x && tap.x < q.x + q.w && tap.y >= q.y && tap.y < q.y + q.h) { auto f = q.f; f(); break; } }
    int d = (keys & DOWN ? 1 : 0) - (keys & UP ? 1 : 0); auto step = [&](int& s, int n) { if (d && n) s = (s + d + n) % n; };
    if (job) return;
    if (!modals.empty()) { auto& m = modals.back(); step(m.sel, m.o.size()); if (keys & A) { auto f = m.o[m.sel].f; modals.pop_back(); f(); } else if (keys & B) { auto f = m.o.back().f; modals.pop_back(); if (f) f(); } return; }
    if (!pages.empty()) { auto& l = pages.back(); step(l.sel, l.p.rows.size()); if (keys & A) { if (!l.p.rows.empty()) { auto f = l.p.rows[l.sel].f; f(); } } else if (keys & X && l.p.x) { auto f = l.p.x; f(); } else if (keys & (B | PLUS)) back(); return; }
    if (pk.on) return pickInput();
    if (keys & PLUS) { quitting = true; return; } if (keys & MINUS && !history) return openSettings(); if (!eng->cfg.connected()) { if (keys & A) { if (easyLogin) googleConnect(); else pageConnect(); } else if (keys & X) pageConnect(); else if (keys & Y) nextLang(); return; }
    if (!failure.empty()) { if (keys & (A | ZR)) { failure.clear(); reload(); } return; } Item* i = cur(); if (!i) { if (keys & A) pageEmulators(); if (keys & ZR) reload(); return; }
    if (history) {
        if (i->revs.empty()) { history = false; return; } step(rsel, i->revs.size()); Rev r = i->revs[rsel]; Item it = *i;
        if (keys & B) history = false; else if (keys & A) { if (!it.here) return pageEmulators(); if (r.here) return toast("Esta versão já está neste Switch"); ask("Voltar para esta versão?", "O save de " + when(r.savedAt) + " passa a valer em todos os dispositivos. O atual continua no histórico.", {{"Restaurar", [=] { doPull(it, r.id); }}, {"Cancelar", [] {}}}); }
        else if (keys & X) { bool p = !r.mark.pinned; run("Salvando", [=] { eng->mark(r.id, [p](core::Mark& m) { m.pinned = p; }); }, [p] { toast(p ? "Versão fixada: nunca será apagada" : "Versão solta"); }); }
        else if (keys & Y) { string n = keyboard("Anotação, ex.: antes do chefe final", r.mark.note, 100); if (!cancelled(n)) run("Salvando", [=] { eng->mark(r.id, [n](core::Mark& m) { m.note = n; }); }); }
        else if (keys & MINUS) { if (!rsel) return toast("Esta é a versão atual; não dá para apagar", true); ask("Apagar esta versão?", when(r.savedAt) + ", de " + r.device + ". Ela some de todos os dispositivos e não volta.", {{"Apagar", [=] { run("Apagando", [=] { eng->mark(r.id, {}, true); }, [] { toast("Versão apagada"); }); }}, {"Cancelar", [] {}}}); modals.back().sel = 1; }
        return;
    }
    if (d) { step(sel, shown.size()); selId = model.items[shown[sel]].id(); } if (keys & L) nextFilter(-1); if (keys & RR) nextFilter(1);
    if (keys & A) primary(*i); else if (keys & ZL) openPicker(*i); else if (keys & X) syncAll(); else if (keys & (Y | RIGHT)) { if (!i->revs.empty()) { history = true; rsel = 0; } } else if (keys & ZR) reload();
}

// Na primeira vez, acha o PPSSPP sozinho quando só existe uma pasta possível.
static void firstRun() { if (!eng->cfg.emus.empty()) return; for (const char* id : {"ppsspp", "retroarch"}) for (auto& p : core::presets()) if (p.id == id) { auto f = core::findFolders(p); if (f.size() == 1) addEmu(p.id, p.name, p.kind, f[0]); } if (!eng->cfg.emus.empty()) eng->saveConfig(); }

int main(int argc, char** argv) {
#ifdef __SWITCH__
    socketInitializeDefault(); nifmInitialize(NifmServiceType_User); plInitialize(PlServiceType_User); romfsInit(); fontDir = "romfs:/"; string dir = "sdmc:/switch/savetide"; padConfigureInput(1, HidNpadStyleSet_NpadStandard); PadState pad; padInitializeDefault(&pad); hidInitializeTouchScreen();
    nroPath = argc > 0 && argv[0] && strlen(argv[0]) > 4 && !strcmp(argv[0] + strlen(argv[0]) - 4, ".nro") ? argv[0] : "sdmc:/switch/savetide/savetide.nro"; remove((nroPath + ".new").c_str()); if (core::exists(nroPath)) remove((nroPath + ".old").c_str());
#else
    core::sdRoot = getenv("ST_SD"); nroPath = core::sdRoot + "/switch/savetide/savetide.nro"; if (getenv("ST_UPD")) core::updateBase = getenv("ST_UPD"); if (getenv("ST_MISS")) lang::missing = [](const string& s) { fprintf(stderr, "FALTA: %s\n", s.c_str()); }; if (auto d = getenv("ST_FAKE_DRIVE")) { core::googleApi = core::googleAuth = d; core::sgdbApi = string(d) + "/api/v2"; } fontDir = getenv("ST_FONTS"); string dir = core::sdRoot + "/switch/savetide"; vector<string> script; { string s = argc > 1 ? argv[1] : "", w; for (char c : s + ",") if (c == ',') { script.push_back(w); w.clear(); } else w += c; } size_t sp = 0;
#endif
    core::netInit(); SDL_Init(SDL_INIT_VIDEO); TTF_Init(); IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG | IMG_INIT_WEBP); SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_Window* win = SDL_CreateWindow("SaveTide", 0, 0, 1920, 1080, 0);
#ifdef __SWITCH__
    R = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
#else
    R = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
#endif
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND); int rc = 0;
    try { core::Engine e(dir); eng = &e; for (auto& t : THEMES) if (e.cfg.theme == t.id) T = &t; e.progress = [](const string& s) { std::lock_guard<std::mutex> g(pm); progressText = s; }; firstRun(); lang::load(fontDir + "en.txt"); applyLang(); songStart(); { string a, b; easyLogin = googleFile(a, b); } if (e.cfg.connected()) { if (e.cfg.syncOnOpen) syncAll(); else reload(); }
        uint32_t last = SDL_GetTicks(); float hold = 0; int held = 0; (void)hold; (void)held;
        while (!quitting || job) {
            keys = 0; tapped = false; SDL_Event ev; while (SDL_PollEvent(&ev)) if (ev.type == SDL_QUIT) quitting = true;
#ifdef __SWITCH__
            if (!appletMainLoop()) quitting = true;
            padUpdate(&pad); u64 k = padGetButtonsDown(&pad), hd = padGetButtons(&pad); struct { u64 n; int k; } M[] = {{HidNpadButton_A, A}, {HidNpadButton_B, B}, {HidNpadButton_X, X}, {HidNpadButton_Y, Y}, {HidNpadButton_AnyUp, UP}, {HidNpadButton_AnyDown, DOWN}, {HidNpadButton_AnyLeft, LEFT}, {HidNpadButton_AnyRight, RIGHT}, {HidNpadButton_L, L}, {HidNpadButton_R, RR}, {HidNpadButton_Plus, PLUS}, {HidNpadButton_Minus, MINUS}, {HidNpadButton_ZR, ZR}, {HidNpadButton_ZL, ZL}}; for (auto& m : M) if (k & m.n) keys |= m.k;
            int dirHeld = hd & HidNpadButton_AnyUp ? UP : hd & HidNpadButton_AnyDown ? DOWN : 0; if (dirHeld && dirHeld == held) { hold += dt; if (hold > .4f) { keys |= dirHeld; hold -= .08f; } } else { held = dirHeld; hold = 0; } // segurar repete
            static bool touching = false; static P start{}, lastT{}; HidTouchScreenState ts{}; if (hidGetTouchScreenStates(&ts, 1) && ts.count > 0) { P p{(float)ts.touches[0].x, (float)ts.touches[0].y}; if (!touching) { start = p; touching = true; } else if (fabsf(p.y - start.y) > 62) { keys |= p.y < start.y ? DOWN : UP; start.y = p.y; start.x = -999; } lastT = p; } else if (touching) { touching = false; if (std::hypot(lastT.x - start.x, lastT.y - start.y) < 24) { tapped = true; tap = lastT; } }
            uint32_t t = SDL_GetTicks(); dt = std::min(.05f, (t - last) / 1000.f); last = t;
#else
            dt = 1 / 30.f; (void)last; if (!job || login.show) { static int wait = 0; if (wait > 0) wait--; else if (sp < script.size()) { string s = script[sp++]; static const std::map<string, int> N = {{"A", A}, {"B", B}, {"X", X}, {"Y", Y}, {"UP", UP}, {"DOWN", DOWN}, {"L", L}, {"R", RR}, {"+", PLUS}, {"-", MINUS}, {"ZR", ZR}, {"ZL", ZL}, {"LEFT", LEFT}, {"RIGHT", RIGHT}}; if (s == "w") wait = 20; else if (s.rfind("tap:", 0) == 0) { tapped = true; sscanf(s.c_str(), "tap:%fx%f", &tap.x, &tap.y); } else if (s.rfind("shot:", 0) == 0) { SDL_Surface* u = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_ARGB8888); draw(); SDL_RenderReadPixels(R, nullptr, u->format->format, u->pixels, u->pitch); IMG_SavePNG(u, s.substr(5).c_str()); SDL_FreeSurface(u); } else if (N.count(s)) keys = N.at(s); } else quitting = true; } else SDL_Delay(5);
#endif
            now += dt; pollJob(); pollUpdate(); input(); SDL_SetRenderDrawColor(R, 0, 0, 0, 255); SDL_RenderClear(R); draw(); SDL_RenderPresent(R); endFrame();
        }
        songStop(); if (upd.th) SDL_WaitThread(upd.th, nullptr); if (pk.on) pickClose(); eng = nullptr;
    } catch (const std::exception& e) { songStop(); SDL_Log("%s", e.what()); rc = 1;
#ifdef __SWITCH__
        ErrorApplicationConfig c; errorApplicationCreate(&c, tr("O SaveTide não conseguiu abrir.").c_str(), tr(e.what()).c_str()); errorApplicationShow(&c);
#endif
    }
    for (auto& [k, f] : fonts) if (f) TTF_CloseFont(f); SDL_DestroyRenderer(R); SDL_DestroyWindow(win); TTF_Quit(); IMG_Quit(); SDL_Quit(); core::netExit();
#ifdef __SWITCH__
    romfsExit(); if (relaunch && core::swapUpdate(nroPath) && envHasNextLoad()) envSetNextLoad(nroPath.c_str(), ("\"" + nroPath + "\"").c_str()); // troca o arquivo e reabre já na versão nova
    plExit(); nifmExit(); socketExit();
#else
    if (relaunch) printf("troca: %d\n", core::swapUpdate(nroPath));
#endif
    return rc;
}
