// Saves dos jogos do próprio Switch, guardados no cofre como os de emulador ("emulador" com id e tipo "switch").
// Cada jogo é um item; a chave é o ID do jogo (16 dígitos). O caminho do "emulador" guarda o usuário do console.
// Funciona como o cloud save da PS Plus: envia, guarda versões e devolve, também para outro Switch e outro usuário.
//
// Segurança da troca: o sistema de saves do console só grava de verdade no "commit". Até lá, qualquer erro
// deixa o save como estava. Antes de trocar, o save atual sempre vai para o cofre (feito em pullInner).
// Fora do console (testes no PC), ST_NATIVE aponta para uma pasta que imita o sistema:
//   ST_NATIVE/usuarios.txt       "ID Nome" por linha
//   ST_NATIVE/<usuário>/<jogo>/  arquivos do save          ST_NATIVE/nomes/<jogo>.txt  nome do jogo
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include "core.hpp"
#ifdef __SWITCH__
#include <switch.h>
#endif
namespace core {
string nativeDir; // pasta do SaveTide no cartão: guarda ícones e o que já foi lido
[[maybe_unused]] static const char* DEV = "stsave";
static const string DEVICE = "-dispositivo"; // saves do console, sem usuário (poucos jogos usam)
[[maybe_unused]] static bool isTid(const string& s) { return s.size() == 16 && s.find_first_not_of("0123456789ABCDEF") == string::npos; }
[[maybe_unused]] static string hex64(uint64_t v) { char b[17]; snprintf(b, 17, "%016llX", (unsigned long long)v); return b; }

#ifdef __SWITCH__
static bool started = false; static bool accOk = false, nsOk = false;
static void start() { if (started) return; started = true; accOk = R_SUCCEEDED(accountInitialize(AccountServiceType_Administrator)) || R_SUCCEEDED(accountInitialize(AccountServiceType_Application)); nsOk = R_SUCCEEDED(nsInitialize()); }
void nativeExit() { if (!started) return; if (accOk) accountExit(); if (nsOk) nsExit(); started = false; }
static string uidHex(const AccountUid& u) { return hex64(u.uid[1]) + hex64(u.uid[0]); }
static bool uidOf(const string& s, AccountUid& u) { if (s.size() != 32) return false; u.uid[1] = strtoull(s.substr(0, 16).c_str(), nullptr, 16); u.uid[0] = strtoull(s.substr(16).c_str(), nullptr, 16); return u.uid[0] || u.uid[1]; }
static string code(::Result r) { char b[40]; snprintf(b, 40, "2%03d-%04d", R_MODULE(r), R_DESCRIPTION(r)); return b; }
vector<NativeUser> nativeUsers() {
    start(); vector<NativeUser> o; if (!accOk) return o; AccountUid u[8]; s32 n = 0; if (R_FAILED(accountListAllUsers(u, 8, &n))) return o;
    for (int i = 0; i < n; i++) { AccountProfile p; AccountProfileBase b{}; string name = "Usuário " + std::to_string(i + 1); if (R_SUCCEEDED(accountGetProfile(&p, u[i]))) { if (R_SUCCEEDED(accountProfileGet(&p, nullptr, &b))) name = string(b.nickname, strnlen(b.nickname, sizeof b.nickname)); accountProfileClose(&p); } o.push_back({uidHex(u[i]), name}); }
    AccountUid last{}; if (R_SUCCEEDED(accountGetLastOpenedUser(&last))) std::stable_partition(o.begin(), o.end(), [&](const NativeUser& x) { return x.id == uidHex(last); }); // o último a jogar primeiro
    return o;
}
static FsSaveDataAttribute attrOf(const string& user, const string& key) {
    FsSaveDataAttribute a{}; bool dev = key.size() > 16; a.application_id = strtoull(key.substr(0, 16).c_str(), nullptr, 16); a.save_data_type = dev ? FsSaveDataType_Device : FsSaveDataType_Account;
    if (!dev && !uidOf(user, a.uid)) throw Error("escolha de novo o usuário do Switch, em Emuladores"); return a;
}
// Nome e ícone do jogo, guardados no cartão para não perguntar de novo ao sistema.
static void describe(const string& tid, string& title, string& icon) {
    string f = nativeDir + "/icons/nativo_" + tid + ".jpg", n = nativeDir + "/icons/nativo_" + tid + ".txt";
    if (exists(n)) { auto b = readFile(n); title.assign(b.begin(), b.end()); if (exists(f)) icon = f; return; } if (!nsOk) return;
    auto d = std::make_unique<NsApplicationControlData>(); u64 size = 0; if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, strtoull(tid.c_str(), nullptr, 16), d.get(), sizeof *d, &size)) || size < sizeof d->nacp) return; // jogo desinstalado: fica o ID
    NacpLanguageEntry* e = nullptr; if (R_SUCCEEDED(nacpGetLanguageEntry(&d->nacp, &e)) && e && e->name[0]) title = string(e->name, strnlen(e->name, sizeof e->name));
    mkdirs(nativeDir + "/icons"); if (size > sizeof d->nacp) { writeFile(f, d->icon, size - sizeof d->nacp); icon = f; } if (!title.empty()) writeFile(n, title.data(), title.size());
}
struct Save { string key; uint64_t sid; uint8_t space; };
static vector<Save> listSaves(const string& user) {
    AccountUid u{}; bool hasUser = uidOf(user, u); vector<Save> o; FsSaveDataInfoReader r; ::Result rc = fsOpenSaveDataInfoReader(&r, FsSaveDataSpaceId_User); if (R_FAILED(rc)) throw Error("o Switch não deixou listar os saves (" + code(rc) + ")");
    FsSaveDataInfo in[32]; s64 n = 0; while (R_SUCCEEDED(fsSaveDataInfoReaderRead(&r, in, 32, &n)) && n > 0) for (s64 i = 0; i < n; i++) {
        auto& s = in[i]; if (!s.application_id) continue;
        if (s.save_data_type == FsSaveDataType_Account && hasUser && !memcmp(&s.uid, &u, sizeof u) && !s.save_data_index) o.push_back({hex64(s.application_id), s.save_data_id, s.save_data_space_id});
        else if (s.save_data_type == FsSaveDataType_Device) o.push_back({hex64(s.application_id) + DEVICE, s.save_data_id, s.save_data_space_id});
    }
    fsSaveDataInfoReaderClose(&r); return o;
}
static string stampOf(const Save& f) { FsSaveDataExtraData x{}; if (R_FAILED(fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(&x, sizeof x, (FsSaveDataSpaceId)f.space, f.sid))) return ""; return std::to_string(x.commit_id) + "-" + std::to_string(x.timestamp); }
NativeMount::NativeMount(const string& user, const string& key) {
    auto a = attrOf(user, key); FsFileSystem fs; ::Result rc = fsOpenSaveDataFileSystem(&fs, FsSaveDataSpaceId_User, &a);
    if (R_FAILED(rc)) throw Error("não consegui abrir o save deste jogo (" + code(rc) + "). Feche o jogo pelo botão Home e tente de novo.");
    if (fsdevMountDevice(DEV, fs) < 0) throw Error("não consegui abrir o save deste jogo"); root = string(DEV) + ":";
}
NativeMount::~NativeMount() { fsdevUnmountDevice(DEV); } // sem commit, o que não foi confirmado se perde
void NativeMount::commit() { ::Result rc = fsdevCommitDevice(DEV); if (R_FAILED(rc)) throw Error("o Switch não confirmou a gravação (" + code(rc) + ")"); }
size_t nativeLimit() { return appletGetAppletType() == AppletType_Application || appletGetAppletType() == AppletType_SystemApplication ? 200u << 20 : 40u << 20; }
#else
static string fake() { auto e = getenv("ST_NATIVE"); return e ? e : ""; }
void nativeExit() {}
vector<NativeUser> nativeUsers() { vector<NativeUser> o; if (fake().empty() || !exists(fake() + "/usuarios.txt")) return o; auto b = readFile(fake() + "/usuarios.txt"); string t(b.begin(), b.end()), l; size_t i = 0; while (i < t.size()) { auto j = t.find('\n', i); if (j == string::npos) j = t.size(); l = t.substr(i, j - i); i = j + 1; auto s = l.find(' '); if (s != string::npos) o.push_back({l.substr(0, s), l.substr(s + 1)}); } return o; }
static void describe(const string& tid, string& title, string&) { string f = fake() + "/nomes/" + tid + ".txt"; if (exists(f)) { auto b = readFile(f); title.assign(b.begin(), b.end()); } }
struct Save { string key; };
static vector<Save> listSaves(const string& user) { vector<Save> o; string d = fake() + "/" + user; if (fake().empty() || !isDir(d)) throw Error("o Switch não deixou listar os saves (simulado)"); for (auto& e : listDir(d)) if (e.dir && (isTid(e.name) || (e.name.size() > 16 && isTid(e.name.substr(0, 16)) && e.name.substr(16) == DEVICE))) o.push_back({e.name}); return o; }
static string stampOf(const Save&) { return ""; } // no teste, sempre relê
NativeMount::NativeMount(const string& user, const string& key) { root = fake() + "/" + user + "/" + key; if (!isDir(root)) throw Error("não consegui abrir o save deste jogo. Feche o jogo pelo botão Home e tente de novo."); }
NativeMount::~NativeMount() {}
void NativeMount::commit() {}
size_t nativeLimit() { auto e = getenv("ST_NATIVE_LIMIT"); return e ? atoll(e) : 200u << 20; }
#endif

// ---------- leitura ----------
// O que já foi lido de cada save, pela marca do último commit: só relê o save que mudou.
static string cacheFile() { return nativeDir + "/nativo.json"; }
std::map<string, Local> scanNative(const Emulator& e) {
    json c; if (exists(cacheFile())) { auto b = readFile(cacheFile()); c = json::parse(b.begin(), b.end(), nullptr, false); } if (!c.is_object()) c = json::object(); json keep = json::object();
    std::map<string, Local> out; int64_t now = time(nullptr);
    for (auto& f : listSaves(e.path)) {
        Local l; l.key = f.key; string tid = f.key.substr(0, 16); describe(tid, l.title, l.icon); if (l.title.empty()) l.title = tid; if (f.key.size() > 16) l.title += " (dados do console)";
        string st = stampOf(f), ck = e.path.substr(0, 8) + "/" + f.key; auto& o = c[ck];
        if (!st.empty() && o.is_object() && o.value("stamp", "") == st) { // nada mudou desde a última leitura
            l.hash = o.value("hash", ""); l.savedAt = o.value("at", (int64_t)0); for (auto& x : o["files"]) { l.files.push_back({x.value("rel", ""), x.value("size", (int64_t)0), 0}); l.size += l.files.back().size; }
        } else {
            NativeMount m(e.path, f.key); vector<string> h;
            std::function<void(const string&, int)> go = [&](const string& rel, int depth) { if (depth > 12) throw Error("pastas demais dentro do save"); for (auto& d : listDir(rel.empty() ? m.root : m.root + "/" + rel)) { string r = rel.empty() ? d.name : rel + "/" + d.name; if (d.dir) go(r, depth + 1); else l.files.push_back({r, 0, 0}); } };
            go("", 0); std::sort(l.files.begin(), l.files.end(), [](const File& a, const File& b) { return a.rel < b.rel; });
            for (auto& x : l.files) { auto b = readFile(m.root + "/" + x.rel); x.size = b.size(); l.size += x.size; h.push_back(sha256hex(b.data(), b.size())); }
            l.hash = nativeHash(l.files, h);
            // O sistema não guarda a hora de cada arquivo: vale a hora do último commit, ou quando o SaveTide notou a mudança.
            auto dash = st.find('-'); int64_t ts = dash == string::npos ? 0 : atoll(st.c_str() + dash + 1); l.savedAt = (ts > 1500000000 ? ts : o.is_object() && o.value("hash", "") == l.hash ? o.value("at", now * 1000) / 1000 : now) * 1000;
        }
        if (l.files.empty()) continue; // save recém-criado e vazio: nada para guardar
        json fs = json::array(); for (auto& x : l.files) fs.push_back({{"rel", x.rel}, {"size", x.size}}); keep[ck] = {{"stamp", st}, {"hash", l.hash}, {"at", l.savedAt}, {"files", fs}};
        out[f.key] = std::move(l);
    }
    for (auto& [k, v] : c.items()) if (k.compare(0, 9, e.path.substr(0, 8) + "/") && !keep.contains(k)) keep[k] = v; // outros usuários
    string s = keep.dump(); try { mkdirs(nativeDir); writeFile(cacheFile(), s.data(), s.size()); } catch (const Error&) {}
    return out;
}

// ---------- troca ----------
static void wipe(const string& root) { for (auto& d : listDir(root)) { string p = root + "/" + d.name; if (d.dir) { wipe(p); if (rmdir(p.c_str())) throw Error("não consegui limpar o save antigo"); } else if (remove(p.c_str())) throw Error("não consegui limpar o save antigo"); } }
static void put(const string& root, const NewFile& f) { string p = root + "/" + f.f.rel; auto s = p.rfind('/'); if (s > root.size()) mkdirs(p.substr(0, s)); FILE* o = fopen(p.c_str(), "wb"); bool ok = o && (f.data.empty() || fwrite(f.data.data(), 1, f.data.size(), o) == f.data.size()); if (o && fclose(o)) ok = false; if (!ok) throw Error("não consegui gravar " + f.f.rel + " no save"); }
void replaceNative(const Emulator& e, const string& key, const vector<NewFile>& files) {
    try { NativeMount m(e.path, key); wipe(m.root); for (auto& f : files) put(m.root, f); m.commit(); return; } // tudo de uma vez: se falhar, nada muda
    catch (const Error& x) { if (string(x.what()).find("Feche o jogo") != string::npos) throw; }
    // O sistema reserva pouco espaço para mudanças ainda não confirmadas; saves grandes vão arquivo por arquivo.
    // O save atual já está no cofre, então dá para voltar se algo falhar no meio.
    NativeMount m(e.path, key); wipe(m.root); m.commit(); for (auto& f : files) { put(m.root, f); m.commit(); }
}
}
