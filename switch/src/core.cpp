#include "core.hpp"
#include <memory>
#include <mutex>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <arpa/inet.h>
#include <curl/curl.h>
#include <dirent.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <zlib.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include <sys/random.h>
#endif

namespace core {
#ifdef __SWITCH__
string sdRoot = "sdmc:";
#else
string sdRoot = "";
#endif
std::function<void()> crashHook = [] {};
static const size_t MAX_BLOB = 256u << 20;

int64_t nowMs() { timeval t; gettimeofday(&t, nullptr); return (int64_t)t.tv_sec * 1000 + t.tv_usec / 1000; }
static string newId(int n) {
    uint8_t b[32];
#ifdef __SWITCH__
    randomGet(b, n);
#else
    if (getrandom(b, n, 0) != n) throw Error("sem números aleatórios");
#endif
    string s; char t[3]; for (int i = 0; i < n; i++) { snprintf(t, 3, "%02x", b[i]); s += t; } return s;
}
static string lower(string s) { for (auto& c : s) c = tolower((unsigned char)c); return s; }
static string baseName(const string& p) { auto i = p.rfind('/'); return i == string::npos ? p : p.substr(i + 1); }
static string dirName(const string& p) { auto i = p.rfind('/'); return i == string::npos ? "" : p.substr(0, i); }
static bool starts(const string& s, const char* p) { return s.compare(0, strlen(p), p) == 0; }
string slug(const string& s) {
    string o; for (unsigned char c : s) { c = tolower(c); if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o += c; else if (!o.empty() && o.back() != '-') o += '-'; }
    while (!o.empty() && o.back() == '-') o.pop_back(); return o;
}

// ---------- SHA-256 ----------
struct Sha {
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19}; uint8_t buf[64]; uint64_t len = 0;
    static uint32_t r(uint32_t x, int n) { return x >> n | x << (32 - n); }
    void block(const uint8_t* p) {
        static const uint32_t k[64] = {0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
        uint32_t w[64], s[8]; for (int i = 0; i < 16; i++) w[i] = p[i*4]<<24 | p[i*4+1]<<16 | p[i*4+2]<<8 | p[i*4+3];
        for (int i = 16; i < 64; i++) w[i] = w[i-16] + (r(w[i-15],7)^r(w[i-15],18)^w[i-15]>>3) + w[i-7] + (r(w[i-2],17)^r(w[i-2],19)^w[i-2]>>10);
        memcpy(s, h, 32);
        for (int i = 0; i < 64; i++) { uint32_t a = s[7] + (r(s[4],6)^r(s[4],11)^r(s[4],25)) + ((s[4]&s[5])^(~s[4]&s[6])) + k[i] + w[i], b = (r(s[0],2)^r(s[0],13)^r(s[0],22)) + ((s[0]&s[1])^(s[0]&s[2])^(s[1]&s[2])); for (int j = 7; j > 0; j--) s[j] = s[j-1]; s[4] += a; s[0] = a + b; }
        for (int i = 0; i < 8; i++) h[i] += s[i];
    }
    void add(const void* d, size_t n) { auto p = (const uint8_t*)d; while (n) { size_t o = len % 64, c = std::min(n, 64 - o); if (!o && n >= 64) { block(p); c = 64; } else { memcpy(buf + o, p, c); if (o + c == 64) block(buf); } len += c; p += c; n -= c; } }
    string hex() { uint64_t bits = len * 8; uint8_t x = 0x80; add(&x, 1); x = 0; while (len % 64 != 56) add(&x, 1); uint8_t l[8]; for (int i = 0; i < 8; i++) l[i] = bits >> (56 - i*8); add(l, 8); string s; char t[9]; for (auto v : h) { snprintf(t, 9, "%08x", (unsigned)v); s += t; } return s; }
};
string sha256hex(const void* d, size_t n) { Sha s; s.add(d, n); return s.hex(); }

// ---------- arquivos ----------
bool isDir(const string& p) { struct stat s; return !p.empty() && stat(p.c_str(), &s) == 0 && S_ISDIR(s.st_mode); }
bool exists(const string& p) { struct stat s; return stat(p.c_str(), &s) == 0; }
void mkdirs(const string& p) { for (size_t i = p.find('/') + 1; i != string::npos && i; ) { i = p.find('/', i); string d = p.substr(0, i); if (!isDir(d)) mkdir(d.c_str(), 0755); if (i == string::npos) break; i++; } if (!isDir(p)) throw Error("não consegui criar a pasta " + p); }
vector<Entry> listDir(const string& p) {
    vector<Entry> o; DIR* d = opendir((p.empty() || p.back() == ':' ? p + "/" : p).c_str()); if (!d) throw Error("não consegui abrir a pasta " + p);
    while (dirent* e = readdir(d)) { string n = e->d_name; if (n != "." && n != "..") o.push_back({n, e->d_type == DT_DIR || (e->d_type == DT_UNKNOWN && isDir(p + "/" + n))}); }
    closedir(d); std::sort(o.begin(), o.end(), [](const Entry& a, const Entry& b) { return lower(a.name) < lower(b.name); }); return o;
}
Bytes readFile(const string& p) {
    FILE* f = fopen(p.c_str(), "rb"); if (!f) throw Error("não consegui ler " + p);
    Bytes b; uint8_t t[16384]; size_t n; while ((n = fread(t, 1, sizeof t, f))) b.insert(b.end(), t, t + n);
    bool bad = ferror(f); fclose(f); if (bad) throw Error("erro de leitura em " + p); return b;
}
static void writeRaw(const string& p, const void* d, size_t n) {
    FILE* f = fopen(p.c_str(), "wb"); if (!f) throw Error("não consegui gravar " + p);
    bool ok = fwrite(d, 1, n, f) == n; ok = fflush(f) == 0 && ok; ok = fsync(fileno(f)) == 0 && ok; ok = fclose(f) == 0 && ok;
    if (!ok) { remove(p.c_str()); throw Error("cartão cheio ou com erro ao gravar " + p); }
}
// Grava ao lado e troca de nome. Se a bateria acabar no meio, readSafe ainda acha uma cópia boa.
void writeFile(const string& p, const void* d, size_t n) { writeRaw(p + ".tmp", d, n); remove(p.c_str()); if (rename((p + ".tmp").c_str(), p.c_str())) throw Error("não consegui gravar " + p); }
static json readSafe(const string& p) { for (const string& f : {p, p + ".tmp"}) if (exists(f)) { auto b = readFile(f); auto j = json::parse(b.begin(), b.end(), nullptr, false); if (j.is_object()) return j; } return nullptr; }
void removeTree(const string& p) { if (isDir(p)) { for (auto& e : listDir(p)) removeTree(p + "/" + e.name); rmdir(p.c_str()); } else remove(p.c_str()); }

// ---------- leitura dos saves ----------
static bool ignored(const string& n) { string l = lower(n); return l == "desktop.ini" || l == "thumbs.db" || l == ".ds_store" || starts(l, "._") || starts(l, ".savetide"); }
static string pspId(const string& t) { if (t.size() < 9) return ""; for (int i = 0; i < 9; i++) if (i < 4 ? !(t[i] >= 'A' && t[i] <= 'Z') : !(t[i] >= '0' && t[i] <= '9')) return ""; return t.substr(0, 9); }
bool classify(const string& kind, const string& rel, string& key) {
    auto s = rel.find('/'); string top = rel.substr(0, s); bool nested = s != string::npos && s + 1 < rel.size();
    if (kind == "psp") { key = pspId(top); if (!key.empty()) return true; key = top; return nested; }
    if (kind == "folders") { key = top; return nested; }
    if (kind == "files") {
        if (top == "PPSSPP" && s != string::npos) return false;
        auto c = rel.rfind('/'); string dir = c == string::npos ? "" : rel.substr(0, c + 1), n = rel.substr(dir.size());
        auto i = lower(n).find(".state"); if (i != string::npos && i > 0) n = n.substr(0, i); else if ((i = n.rfind('.')) != string::npos && i > 0) n = n.substr(0, i);
        key = dir + n; return true;
    }
    if (kind == "single") { key = "tudo"; return true; }
    if (kind == "switch") { key = ""; return true; } // o zip inteiro é de um jogo
    return false;
}
bool safeRel(const string& r) {
    if (r.empty() || r[0] == '/' || r.find_first_of(string("\\:\0", 3)) != string::npos) return false;
    size_t i = 0; while (true) { auto j = r.find('/', i); string p = r.substr(i, j == string::npos ? j : j - i); if (p.empty() || p == "." || p == "..") return false; if (j == string::npos) return true; i = j + 1; }
}
string nativeHash(const vector<File>& f, const vector<string>& h);
static string treeHash(const vector<File>& f, const vector<string>& h) { Sha s; for (size_t i = 0; i < f.size(); i++) { string t = f[i].rel + "\n" + std::to_string(f[i].size) + "\n" + h[i] + "\n"; s.add(t.data(), t.size()); } return s.hex().substr(0, 32); }
static void walk(const string& root, const string& rel, const std::function<void(const string&, struct stat&)>& f, int depth = 0) {
    if (depth > 12) throw Error("pastas demais dentro de " + root);
    for (auto& e : listDir(rel.empty() ? root : root + "/" + rel)) {
        if (ignored(e.name)) continue; string r = rel.empty() ? e.name : rel + "/" + e.name;
        if (e.dir) { walk(root, r, f, depth + 1); continue; }
        struct stat s; if (stat((root + "/" + r).c_str(), &s)) throw Error("não consegui ler " + r); f(r, s);
    }
}
static uint32_t le(const uint8_t* p, int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v |= (uint32_t)p[i] << (8 * i); return v; }
static string validUtf8(const string& s) { json j = s; return json::parse(j.dump(-1, ' ', false, json::error_handler_t::ignore)).get<string>(); }
string sfoTitle(const Bytes& b) {
    if (b.size() < 20 || memcmp(b.data(), "\0PSF", 4)) return "";
    size_t keys = le(&b[8], 4), data = le(&b[12], 4), n = le(&b[16], 4);
    for (size_t i = 0; i < n && 36 + i * 16 <= b.size(); i++) {
        const uint8_t* e = &b[20 + i * 16]; size_t k = keys + le(e, 2), sz = le(e + 4, 4), off = data + le(e + 12, 4);
        if (k + 6 > b.size() || off > b.size() || sz > b.size() - off) return "";
        if (memcmp(&b[k], "TITLE\0", 6)) continue;
        string t((const char*)&b[off], strnlen((const char*)&b[off], sz)), o; t = validUtf8(t);
        for (char c : t) { if (strchr(" \n\r\t", c)) { if (!o.empty() && o.back() != ' ') o += ' '; } else o += c; }
        while (!o.empty() && o.back() == ' ') o.pop_back(); return o;
    }
    return "";
}
static std::map<string, string> hashes; static std::set<string> hashUsed; static bool hashDirty = false; static string hashFile; static std::mutex hashMu;
void loadHashes(const string& dir) { std::lock_guard<std::mutex> g(hashMu); hashFile = dir + "/hashes.json"; json j = readSafe(hashFile); if (j.is_object()) for (auto& [k, v] : j.items()) if (v.is_string()) hashes[k] = v; }
void saveHashes() { std::lock_guard<std::mutex> g(hashMu); if (!hashDirty || hashFile.empty()) return; json j = json::object(); for (auto& [k, v] : hashes) if (hashUsed.count(k)) j[k] = v; string s = j.dump(); try { writeFile(hashFile, s.data(), s.size()); hashDirty = false; } catch (const Error&) {} } // só o que ainda existe
std::map<string, Local> scan(const Emulator& e) {
    if (e.kind == "switch") return scanNative(e);
    if (!isDir(e.path)) throw Error("pasta não encontrada: " + e.path);
    recover(e.path);
    std::map<string, Local> out;
    walk(e.path, "", [&](const string& rel, struct stat& s) { string k; if (!classify(e.kind, rel, k)) return; auto& l = out[k]; l.key = l.title = k; l.files.push_back({rel, (int64_t)s.st_size, (int64_t)s.st_mtime}); });
    for (auto& [k, l] : out) {
        std::sort(l.files.begin(), l.files.end(), [](const File& a, const File& b) { return a.rel < b.rel; });
        vector<string> h;
        if (e.kind == "single") l.title = e.name; if (e.kind == "files") l.title = baseName(k);
        for (auto& f : l.files) {
            string p = e.path + "/" + f.rel, n = lower(baseName(f.rel)), ck = p + "|" + std::to_string(f.size) + "|" + std::to_string(f.mtime); bool need = e.kind == "psp" && (n == "param.sfo" || n == "icon0.png");
            auto c = hashes.find(ck); if (!need && f.mtime > 0 && c != hashes.end()) { h.push_back(c->second); hashUsed.insert(ck); l.size += f.size; l.savedAt = std::max(l.savedAt, f.mtime * 1000); continue; } // arquivo igual ao da última leitura
            auto b = readFile(p); f.size = b.size(); h.push_back(sha256hex(b.data(), b.size())); if (f.mtime > 0 && std::llabs((int64_t)time(nullptr) - f.mtime) > 10) { string k2 = p + "|" + std::to_string(f.size) + "|" + std::to_string(f.mtime); hashes[k2] = h.back(); hashUsed.insert(k2); hashDirty = true; }
            l.size += f.size; l.savedAt = std::max(l.savedAt, f.mtime * 1000);
            if (e.kind == "psp") { if (n == "param.sfo" && l.title == k) { string t = sfoTitle(b); if (!t.empty()) l.title = t; } if (n == "icon0.png" && l.icon.empty()) l.icon = p; }
        }
        l.hash = treeHash(l.files, h);
    }
    return out;
}

// ---------- zip ----------
static void w(Bytes& b, uint64_t v, int n) { while (n--) { b.push_back(v & 255); v >>= 8; } }
Bytes pack(const Emulator& e, Local& l) {
    if (e.kind == "switch") { // lê direto do sistema de saves do console
        if ((size_t)l.size > nativeLimit()) throw Error("save grande demais para abrir agora. Abra o SaveTide segurando R ao iniciar um jogo, para ter mais memória");
        NativeMount m(e.path, l.key); Emulator t = e; t.kind = "single"; t.path = m.root; return pack(t, l);
    }
    Bytes out, cd; vector<string> h;
    for (auto& f : l.files) {
        Bytes d = readFile(e.path + "/" + f.rel), c; f.size = d.size(); h.push_back(sha256hex(d.data(), d.size()));
        z_stream z{}; if (deflateInit2(&z, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) throw Error("sem memória para compactar");
        c.resize(deflateBound(&z, d.size()) + 16); z.next_in = d.data(); z.avail_in = d.size(); z.next_out = c.data(); z.avail_out = c.size(); int r = deflate(&z, Z_FINISH); c.resize(z.total_out); deflateEnd(&z); if (r != Z_STREAM_END) throw Error("falha ao compactar");
        uint32_t crc = crc32(0, d.data(), d.size()), off = out.size(); time_t mt = f.mtime; tm g{}; gmtime_r(&mt, &g);
        uint32_t dos = g.tm_year >= 80 ? (uint32_t)(g.tm_year - 80) << 25 | (g.tm_mon + 1) << 21 | g.tm_mday << 16 | g.tm_hour << 11 | g.tm_min << 5 | g.tm_sec / 2 : 1 << 21 | 1 << 16;
        auto head = [&](Bytes& b) { w(b, 20, 2); w(b, 0x800, 2); w(b, 8, 2); w(b, dos, 4); w(b, crc, 4); w(b, c.size(), 4); w(b, d.size(), 4); w(b, f.rel.size(), 2); w(b, 9, 2); };
        auto extra = [&](Bytes& b) { w(b, 0x5455, 2); w(b, 5, 2); w(b, 1, 1); w(b, f.mtime, 4); }; // horário exato em UTC
        w(out, 0x04034b50, 4); head(out); out.insert(out.end(), f.rel.begin(), f.rel.end()); extra(out); out.insert(out.end(), c.begin(), c.end());
        w(cd, 0x02014b50, 4); w(cd, 20, 2); head(cd); w(cd, 0, 2); w(cd, 0, 2); w(cd, 0, 2); w(cd, 0, 4); w(cd, off, 4); cd.insert(cd.end(), f.rel.begin(), f.rel.end()); extra(cd);
    }
    uint32_t off = out.size(); out.insert(out.end(), cd.begin(), cd.end()); w(out, 0x06054b50, 4); w(out, 0, 4); w(out, l.files.size(), 2); w(out, l.files.size(), 2); w(out, cd.size(), 4); w(out, off, 4); w(out, 0, 2);
    l.hash = treeHash(l.files, h); return out;
}
vector<NewFile> unpack(const string& kind, const string& key, const string& hash, const Bytes& b) {
    auto bad = [] { return Error("o backup está danificado; nada foi alterado"); };
    if (b.size() < 22) throw bad(); size_t e = b.size() - 22; while (le(&b[e], 4) != 0x06054b50) { if (!e) throw bad(); e--; }
    size_t n = le(&b[e + 10], 2), p = le(&b[e + 16], 4), total = 0; vector<NewFile> out;
    for (size_t i = 0; i < n; i++) {
        if (p > b.size() || b.size() - p < 46 || le(&b[p], 4) != 0x02014b50) throw bad();
        size_t m = le(&b[p + 10], 2), cs = le(&b[p + 20], 4), us = le(&b[p + 24], 4), nl = le(&b[p + 28], 2), xl = le(&b[p + 30], 2), cl = le(&b[p + 32], 2), lo = le(&b[p + 42], 4);
        if (b.size() - p - 46 < nl) throw bad(); string name((const char*)&b[p + 46], nl); p += 46 + nl + xl + cl;
        if (!name.empty() && name.back() == '/') continue;
        string k; if (!safeRel(name) || !classify(kind, name, k) || (kind != "switch" && k != key)) throw Error("backup recusado: arquivo estranho no zip");
        if (lo > b.size() || b.size() - lo < 30 || le(&b[lo], 4) != 0x04034b50) throw bad(); size_t d = lo + 30 + le(&b[lo + 26], 2) + le(&b[lo + 28], 2);
        if (d > b.size() || b.size() - d < cs || (total += us) > MAX_BLOB) throw bad();
        NewFile f; f.f = {name, (int64_t)us, 0}; f.data.resize(us);
        if (m == 0) { if (cs != us) throw bad(); memcpy(f.data.data(), &b[d], us); }
        else if (m == 8) { z_stream z{}; uint8_t dummy; if (inflateInit2(&z, -15) != Z_OK) throw bad(); z.next_in = (Bytef*)&b[d]; z.avail_in = cs; z.next_out = us ? f.data.data() : &dummy; z.avail_out = us; int r = inflate(&z, Z_FINISH); size_t t = z.total_out; inflateEnd(&z); if (r != Z_STREAM_END || t != us) throw bad(); }
        else throw bad();
        out.push_back(std::move(f));
    }
    std::sort(out.begin(), out.end(), [](const NewFile& a, const NewFile& b) { return a.f.rel < b.f.rel; });
    vector<File> fs; vector<string> hs; for (auto& f : out) { fs.push_back(f.f); hs.push_back(sha256hex(f.data.data(), f.data.size())); }
    if (out.empty() || treeHash(fs, hs) != hash) throw Error("o backup não passou na conferência; nada foi alterado");
    return out;
}

// ---------- troca segura do save ----------
static const char* LISTA = ".savetide-lista";
static void move(const string& a, const string& b) { crashHook(); mkdirs(dirName(b)); if (rename(a.c_str(), b.c_str())) throw Error("não consegui mover " + baseName(a)); }
void recover(const string& root) {
    for (auto& d : listDir(root)) {
        if (!d.dir || !starts(d.name, ".savetide-")) continue; string p = root + "/" + d.name, lf = p + "/" + LISTA;
        if (exists(lf)) {
            auto b = readFile(lf); std::set<string> old; vector<string> neu; string t(b.begin(), b.end()); size_t i = 0;
            while (i < t.size()) { auto j = t.find('\n', i); if (j == string::npos) j = t.size(); string l = t.substr(i, j - i); i = j + 1; if (l.size() > 1 && safeRel(l.substr(1))) { if (l[0] == '-') old.insert(l.substr(1)); else neu.push_back(l.substr(1)); } }
            for (auto& r : neu) { if (old.count(r) && !exists(p + "/" + r)) continue; string f = root + "/" + r; if (exists(f) && remove(f.c_str())) throw Error("não consegui desfazer uma troca interrompida"); rmdir(dirName(f).c_str()); }
            for (auto& r : old) if (exists(p + "/" + r)) { mkdirs(dirName(root + "/" + r)); if (rename((p + "/" + r).c_str(), (root + "/" + r).c_str())) throw Error("não consegui desfazer uma troca interrompida"); }
            if (remove(lf.c_str())) throw Error("não consegui desfazer uma troca interrompida");
        }
        removeTree(p);
    }
}
void replace(const Emulator& e, const Local* old, const vector<NewFile>& files) {
    mkdirs(e.path); string id = newId(4), tmp = e.path + "/.savetide-novo-" + id, bak = e.path + "/.savetide-antigo-" + id, list;
    try {
        mkdirs(tmp); mkdirs(bak);
        for (auto& f : files) { string p = tmp + "/" + f.f.rel; mkdirs(dirName(p)); writeRaw(p, f.data.data(), f.data.size()); list += "+" + f.f.rel + "\n"; }
        if (old) for (auto& f : old->files) list += "-" + f.rel + "\n";
        writeRaw(bak + "/" + LISTA + ".tmp", list.data(), list.size()); if (rename((bak + "/" + LISTA + ".tmp").c_str(), (bak + "/" + LISTA).c_str())) throw Error("erro ao preparar a troca");
        if (old) for (auto& f : old->files) move(e.path + "/" + f.rel, bak + "/" + f.rel);
        for (auto& f : files) move(tmp + "/" + f.f.rel, e.path + "/" + f.f.rel);
        if (remove((bak + "/" + LISTA).c_str())) throw Error("erro ao concluir a troca"); // daqui em diante a troca vale
    } catch (const Error& x) { recover(e.path); throw Error(string("o save antigo foi mantido: ") + x.what()); }
    removeTree(tmp); removeTree(bak);
    if (old) for (auto& f : old->files) for (string d = dirName(f.rel); !d.empty(); d = dirName(d)) if (rmdir((e.path + "/" + d).c_str())) break;
}

string nativeHash(const vector<File>& f, const vector<string>& h) { return treeHash(f, h); }

// ---------- rede ----------
void netInit() { curl_global_init(CURL_GLOBAL_DEFAULT); }
// A conexão fica aberta entre os pedidos: no console, refazer a conexão segura toda vez é o que mais demora.
static std::mutex lineMu; static CURL* line = nullptr;
static void dropLine() { if (line) curl_easy_cleanup(line); line = nullptr; }
void netExit() { { std::lock_guard<std::mutex> g(lineMu); dropLine(); } curl_global_cleanup(); }
static size_t onData(char* p, size_t s, size_t n, void* u) { auto b = (Bytes*)u; if (b->size() + s * n > MAX_BLOB) return 0; b->insert(b->end(), p, p + s * n); return s * n; }
static size_t onHead(char* p, size_t s, size_t n, void* u) { string l(p, s * n); if (lower(l.substr(0, 9)) == "location:") { l = l.substr(9); while (!l.empty() && isspace((unsigned char)l.back())) l.pop_back(); while (!l.empty() && l[0] == ' ') l.erase(0, 1); *(string*)u = l; } return s * n; }
static int onProgress(void* u, curl_off_t total, curl_off_t done, curl_off_t, curl_off_t) { (*(const std::function<void(int64_t, int64_t)>*)u)(done, total); return 0; }
static Reply perform(CURL* c, const Request& q) {
    if (!c) throw NetError("falha na rede", false); Reply out; static const char none = 0;
    curl_slist* h = curl_slist_append(nullptr, "Expect:"); if (!q.type.empty()) h = curl_slist_append(h, ("Content-Type: " + q.type).c_str()); h = curl_slist_append(h, "User-Agent: SaveTide"); if (!q.depth.empty()) h = curl_slist_append(h, ("Depth: " + q.depth).c_str()); if (!q.bearer.empty()) h = curl_slist_append(h, ("Authorization: Bearer " + q.bearer).c_str());
    curl_easy_setopt(c, CURLOPT_URL, q.url.c_str()); curl_easy_setopt(c, CURLOPT_HTTPHEADER, h); curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, q.method.c_str());
    if (!q.user.empty()) { curl_easy_setopt(c, CURLOPT_HTTPAUTH, CURLAUTH_BASIC); curl_easy_setopt(c, CURLOPT_USERNAME, q.user.c_str()); curl_easy_setopt(c, CURLOPT_PASSWORD, q.pass.c_str()); }
    curl_easy_setopt(c, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS)); curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onData); curl_easy_setopt(c, CURLOPT_WRITEDATA, &out.body); curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, onHead); curl_easy_setopt(c, CURLOPT_HEADERDATA, &out.location);
    curl_easy_setopt(c, CURLOPT_TCP_KEEPALIVE, 1L); curl_easy_setopt(c, CURLOPT_MAXAGE_CONN, 50L); curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, ""); curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L); curl_easy_setopt(c, CURLOPT_TIMEOUT, q.timeout); curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    if (q.body || q.method == "POST" || q.method == "PUT") { curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)(q.body ? q.body->size() : 0)); curl_easy_setopt(c, CURLOPT_POSTFIELDS, q.body && !q.body->empty() ? (const char*)q.body->data() : &none); }
    if (q.follow) { curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L); curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L); curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, q.url.compare(0, 8, "https://") ? (long)CURLPROTO_HTTP : (long)CURLPROTO_HTTPS); }
    if (q.progress) { curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, onProgress); curl_easy_setopt(c, CURLOPT_XFERINFODATA, &q.progress); curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L); }
    CURLcode r = curl_easy_perform(c); long code = 0; curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code); curl_slist_free_all(h);
    if (r != CURLE_OK) throw NetError(string("falha na rede: ") + curl_easy_strerror(r), r == CURLE_COULDNT_CONNECT || r == CURLE_OPERATION_TIMEDOUT || r == CURLE_COULDNT_RESOLVE_HOST);
    out.code = code; return out;
}
Reply request(const Request& q) {
    std::unique_lock<std::mutex> g(lineMu, std::defer_lock); if (q.follow || !g.try_lock()) { std::unique_ptr<CURL, void (*)(CURL*)> t(curl_easy_init(), curl_easy_cleanup); return perform(t.get(), q); } // já em uso: conexão própria
    bool used = line; if (line) curl_easy_reset(line); else line = curl_easy_init();
    try { return perform(line, q); } catch (const NetError&) { dropLine(); if (!used || (q.method != "GET" && q.method != "PROPFIND")) throw; } // a conexão guardada pode ter caído (modo repouso): leituras tentam de novo
    line = curl_easy_init(); try { return perform(line, q); } catch (const NetError&) { dropLine(); throw; }
}
static string encPath(const string& p) { string o; char t[4]; for (unsigned char c : p) if (isalnum(c) || strchr("-_.~/", c)) o += c; else { snprintf(t, 4, "%%%02X", c); o += t; } return o; }
int Engine::http(const string& method, const string& path, const Bytes* body, Bytes& out, long timeout) {
    if (cfg.url.empty()) throw Error("conecte ao Google Drive ou ao PC primeiro");
    static const string pf = "<?xml version=\"1.0\"?><propfind xmlns=\"DAV:\"><prop><resourcetype/></prop></propfind>"; static const Bytes pb(pf.begin(), pf.end()); bool find = method == "PROPFIND", pc = cfg.mode == "pc";
    Request q; q.method = method; q.url = cfg.url; while (!q.url.empty() && q.url.back() == '/') q.url.pop_back(); q.url += "/" + encPath(path); q.user = cfg.user.empty() ? "switch" : cfg.user; q.pass = cfg.pass; q.timeout = timeout; q.body = find ? &pb : body; if (find) { q.depth = "1"; q.type = "application/xml"; } else if (method == "PUT") q.type = "application/octet-stream";
    Reply r; try { r = request(q); } catch (const NetError& e) { if (!e.unreachable) throw; throw Error(pc ? "não achei o PC. O SaveTide está aberto lá e no mesmo Wi-Fi?" : "a nuvem não respondeu. Confira o Wi-Fi e o endereço."); }
    if (r.code == 401) throw Error(pc ? "código errado. Veja o código atual no programa do PC." : "usuário ou senha não aceitos");
    if (r.code == 429) throw Error("muitas tentativas erradas; espere um minuto");
    if (r.code == 507) throw Error("a nuvem está sem espaço");
    out = std::move(r.body); return r.code;
}
bool Engine::googleFromPc(const string& url, const string& code, string& id, string& secret) {
    Request q; q.method = "GET"; q.url = url + "/google.json"; q.user = "switch"; q.pass = code; q.timeout = 15; Reply r; try { r = request(q); } catch (const NetError& e) { throw Error("não achei o PC. O SaveTide está aberto lá e no mesmo Wi-Fi?"); }
    if (r.code == 401) throw Error("código errado. Veja o código atual no programa do PC."); if (r.code == 429) throw Error("muitas tentativas erradas; espere um minuto"); return r.code == 200 && googleFromJson(r.text(), id, secret);
}
Drive& Engine::gd() { if (!drive) drive = std::make_unique<Drive>(cfg, dir + "/gdrive.json"); return *drive; }
static string codeMsg(const char* op, int c) { return string("não consegui ") + op + " (código " + std::to_string(c) + ")"; }
static string unesc(const string& s) { string o; for (size_t i = 0; i < s.size(); i++) if (s[i] == '%' && i + 2 < s.size()) { o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += s[i]; return o; }
vector<string> Engine::list(const string& d) {
    if (cfg.mode == "gdrive") return gd().list(d);
    Bytes b; int c = http("PROPFIND", d + "/", nullptr, b, 30); if (c == 404) return {}; if (c != 207) throw Error(codeMsg("listar o cofre", c));
    // Só interessa o conteúdo das tags <href>, com qualquer prefixo (D:href, d:href, href).
    string x(b.begin(), b.end()); vector<string> o; size_t i = 0;
    while ((i = x.find("href", i)) != string::npos) { size_t a = i; i += 4; size_t t = x.rfind('<', a), g = x.find('>', a); if (t == string::npos || g == string::npos || x[t + 1] == '/' || x.find_first_of(" >", t) < a) continue; size_t z = x.find('<', g); if (z == string::npos) break; string h = unesc(x.substr(g + 1, z - g - 1)); i = z; while (!h.empty() && (h.back() == '/' || isspace((unsigned char)h.back()))) h.pop_back(); string n = baseName(h); if (n != d && !n.empty()) o.push_back(n); i = x.find('>', i); }
    return o;
}
bool Engine::get(const string& p, Bytes& o) { if (cfg.mode == "gdrive") return gd().get(p, o); int c = http("GET", p, nullptr, o); if (c == 404) return false; if (c != 200) throw Error(codeMsg("baixar", c)); return true; }
void Engine::put(const string& p, const Bytes& b, bool fresh) { // fresh = nome inédito
    if (cfg.mode == "gdrive") return fresh ? gd().create(p, b) : gd().put(p, b);
    Bytes o; string d = dirName(p); size_t i = 0;
    while (!d.empty() && i != string::npos) { i = d.find('/', i + 1); string s = d.substr(0, i); if (!made.count(s)) { int c = http("MKCOL", s + "/", nullptr, o, 30); if (c != 201 && c != 405 && c != 301 && c != 409 && c != 200) throw Error(codeMsg("criar pasta no cofre", c)); made.insert(s); } }
    int c = http("PUT", p, &b, o); if (c < 200 || c > 299) throw Error(codeMsg("enviar", c));
}
void Engine::del(const string& p) { if (cfg.mode == "gdrive") return gd().del(p); Bytes o; http("DELETE", p, nullptr, o, 30); }

vector<Found> Engine::discover() {
    vector<Found> out; int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) throw Error("sem rede"); int on = 1; setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    vector<uint32_t> to{INADDR_BROADCAST};
#ifdef __SWITCH__
    u32 ip = 0, mask = 0, gw = 0, d1 = 0, d2 = 0; if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gw, &d1, &d2)) && ip) to.push_back(ntohl(ip | ~mask)); // broadcast da rede de casa
#else
    to = {INADDR_LOOPBACK};
#endif
    for (int round = 0; round < 3 && out.empty(); round++) {
        for (auto a : to) { sockaddr_in d{}; d.sin_family = AF_INET; d.sin_port = htons(8787); d.sin_addr.s_addr = htonl(a); sendto(s, "SAVETIDE?", 9, 0, (sockaddr*)&d, sizeof d); }
        for (int64_t end = nowMs() + 900; nowMs() < end;) {
            fd_set f; FD_ZERO(&f); FD_SET(s, &f); timeval t{0, 200000}; if (select(s + 1, &f, nullptr, nullptr, &t) <= 0) continue;
            char b[512]; sockaddr_in from{}; socklen_t fl = sizeof from; int n = recvfrom(s, b, sizeof b, 0, (sockaddr*)&from, &fl); if (n <= 0) continue;
            auto j = json::parse(b, b + n, nullptr, false); if (!j.is_object() || j.value("app", json()) != "savetide" || !j["port"].is_number_integer() || !j["name"].is_string()) continue;
            string h = inet_ntoa(from.sin_addr); if (std::none_of(out.begin(), out.end(), [&](const Found& x) { return x.host == h; })) out.push_back({j["name"], h, j["port"]});
        }
    }
    close(s); return out;
}

// ---------- motor ----------
template <class T> static T val(const json& j, const char* k, T d) { try { auto i = j.find(k); if (i != j.end() && !i->is_null()) return i->get<T>(); } catch (const json::exception&) {} return d; }
Engine::Engine(string d) : dir(std::move(d)) {
    nativeDir = dir; loadHashes(dir);
    mkdirs(dir); mkdirs(dir + "/icons"); json j = readSafe(dir + "/config.json"); if (!j.is_object()) j = json::object();
    cfg.deviceId = val<string>(j, "deviceId", ""); cfg.deviceName = val<string>(j, "deviceName", "Switch"); cfg.mode = val<string>(j, "mode", ""); cfg.url = val<string>(j, "url", ""); cfg.user = val<string>(j, "user", ""); cfg.pass = val<string>(j, "pass", ""); cfg.gId = val<string>(j, "googleId", ""); cfg.gSecret = val<string>(j, "googleSecret", ""); cfg.gRefresh = val<string>(j, "googleRefresh", ""); cfg.theme = val<string>(j, "theme", "mare"); cfg.thumb = val<string>(j, "thumb", "v"); cfg.lang = val<string>(j, "lang", "");
    cfg.keep = val(j, "keep", 20); cfg.motion = val(j, "motion", true); cfg.music = val(j, "music", true); cfg.updates = val(j, "updates", true); cfg.volume = std::max(0, std::min(100, val(j, "volume", 40))); cfg.confirm = val(j, "confirm", true); cfg.syncOnOpen = val(j, "syncOnOpen", false); cfg.bigText = val(j, "bigText", false); cfg.abc = val(j, "abc", false);
    if (j.contains("emulators") && j["emulators"].is_array()) for (auto& e : j["emulators"]) cfg.emus.push_back({val<string>(e, "id", ""), val<string>(e, "name", ""), val<string>(e, "kind", "files"), val<string>(e, "path", ""), val(e, "enabled", true)});
    bases = readSafe(dir + "/sync.json"); if (!bases.is_object()) bases = json::object();
    if (cfg.deviceId.empty()) { cfg.deviceId = newId(6); saveConfig(); } place = where();
}
string Engine::where() { string w; for (auto& x : {cfg.mode, cfg.url, cfg.user, cfg.pass, cfg.gId, cfg.gSecret, cfg.gRefresh, cfg.deviceId}) w += x + "\n"; return w; } // identifica o cofre em uso
void Engine::saveConfig() {
    json j = {{"deviceId", cfg.deviceId}, {"deviceName", cfg.deviceName}, {"mode", cfg.mode}, {"url", cfg.url}, {"user", cfg.user}, {"pass", cfg.pass}, {"googleId", cfg.gId}, {"googleSecret", cfg.gSecret}, {"googleRefresh", cfg.gRefresh}, {"theme", cfg.theme}, {"thumb", cfg.thumb}, {"lang", cfg.lang}, {"keep", cfg.keep}, {"motion", cfg.motion}, {"music", cfg.music}, {"volume", cfg.volume}, {"confirm", cfg.confirm}, {"syncOnOpen", cfg.syncOnOpen}, {"updates", cfg.updates}, {"bigText", cfg.bigText}, {"abc", cfg.abc}, {"emulators", json::array()}};
    for (auto& e : cfg.emus) j["emulators"].push_back({{"id", e.id}, {"name", e.name}, {"kind", e.kind}, {"path", e.path}, {"enabled", e.enabled}});
    string s = j.dump(1, ' ', false, json::error_handler_t::replace); writeFile(dir + "/config.json", s.data(), s.size()); string w = where(); if (w != place) { made.clear(); drive.reset(); place = w; } // mudar o tema não refaz o login
}
const Emulator* Engine::emu(const string& id) { for (auto& e : cfg.emus) if (e.id == id && e.enabled) return &e; return nullptr; }
string Engine::baseHash(const string& k) { return val<string>(bases, (vaultId + "|" + k).c_str(), ""); }
void Engine::setBase(const string& k, const string& h) { if (baseHash(k) == h) return; bases[vaultId + "|" + k] = h; string s = bases.dump(); writeFile(dir + "/sync.json", s.data(), s.size()); }

static Mark toMark(const json& m) { return {val(m, "deleted", false), val(m, "pinned", false), val<string>(m, "note", ""), val<int64_t>(m, "at", 0)}; }
static Rev toRev(const json& r) { Rev v; v.id = val<string>(r, "id", ""); v.emu = val<string>(r, "emu", ""); v.game = val<string>(r, "game", ""); v.title = val<string>(r, "title", v.game); v.hash = val<string>(r, "hash", ""); v.blob = val<string>(r, "blob", ""); v.icon = val<string>(r, "icon", ""); v.restoredFrom = val<string>(r, "restoredFrom", ""); v.seq = val<int64_t>(r, "seq", 0); v.size = val<int64_t>(r, "size", 0); v.savedAt = val<int64_t>(r, "savedAt", 0); v.createdAt = val<int64_t>(r, "createdAt", 0); v.files = val(r, "files", 0); v.autoBak = val(r, "auto", false); return v; }
static json fromRev(const Rev& v) { json r = {{"id", v.id}, {"seq", v.seq}, {"emu", v.emu}, {"game", v.game}, {"title", v.title}, {"hash", v.hash}, {"size", v.size}, {"files", v.files}, {"savedAt", v.savedAt}, {"createdAt", v.createdAt}, {"blob", v.blob}}; if (!v.icon.empty()) r["icon"] = v.icon; if (!v.restoredFrom.empty()) r["restoredFrom"] = v.restoredFrom; if (v.autoBak) r["auto"] = true; return r; }

void Engine::open() {
    Bytes b; warns.clear(); vaultId.clear(); hold = pending = false; trash.clear(); newBases.clear(); json head;
    if (!get("savetide.json", b)) { head = {{"format", 1}, {"id", newId(8)}}; string s = head.dump(); put("savetide.json", Bytes(s.begin(), s.end())); }
    else head = json::parse(b.begin(), b.end(), nullptr, false);
    if (!head.is_object() || val<string>(head, "id", "").empty()) throw Error("este endereço respondeu, mas não parece um cofre do SaveTide");
    if (val(head, "format", 1) > 1) throw Error("este cofre é de uma versão mais nova; atualize o SaveTide do Switch");
    vaultId = head["id"];
    json emus = json::array(); for (auto& e : cfg.emus) if (e.enabled) emus.push_back({{"id", e.id}, {"name", e.name}, {"kind", e.kind}});
    json mine = {{"format", 1}, {"id", cfg.deviceId}, {"revs", json::array()}, {"marks", json::object()}}; bool dirty = true; journals.clear();
    for (auto& n : list("devices")) {
        if (n.size() < 6 || n.substr(n.size() - 5) != ".json" || n[0] == '.') continue; bool isMe = n == cfg.deviceId + ".json";
        if (!get("devices/" + n, b)) continue; json j = json::parse(b.begin(), b.end(), nullptr, false);
        if (!j.is_object() || val<string>(j, "id", "") + ".json" != n) { if (isMe) throw Error("não consegui ler o diário deste Switch no cofre"); warns.push_back(n); continue; }
        if (isMe) { mine = j; dirty = val<string>(j, "name", "") != cfg.deviceName || j["emulators"] != emus; continue; }
        Journal o; o.raw = j; o.id = val<string>(j, "id", ""); o.name = val<string>(j, "name", "?"); journals.push_back(o);
    }
    mine["name"] = cfg.deviceName; mine["platform"] = "switch"; mine["emulators"] = emus; if (!mine["revs"].is_array()) mine["revs"] = json::array(); if (!mine["marks"].is_object()) mine["marks"] = json::object();
    me = mine; if (dirty) saveJournal(); merge();
}
void Engine::saveJournal() { if (hold) { pending = true; return; } me["updated"] = nowMs(); string s = me.dump(1, ' ', false, json::error_handler_t::replace); put("devices/" + cfg.deviceId + ".json", Bytes(s.begin(), s.end())); pending = false; auto t = std::move(trash); trash.clear(); for (auto& b : t) try { del(b); } catch (const Error&) {} }
void Engine::flush() { hold = false; auto n = std::move(newBases); newBases.clear(); if (!pending) return; progress("Guardando no cofre"); saveJournal(); for (auto& [k, h] : n) setBase(k, h); }
void Engine::merge() {
    items.clear(); known.clear(); covers.clear(); sgKey.clear(); int64_t sgAt = 0; seq = 0; std::map<string, Mark> marks; vector<std::pair<const json*, string>> all{{&me, cfg.deviceName}}; for (auto& j : journals) all.push_back({&j.raw, j.name});
    for (auto& [j, n] : all) if (j->contains("marks") && (*j)["marks"].is_object()) for (auto& [id, m] : (*j)["marks"].items()) { Mark k = toMark(m); seq = std::max(seq, k.at); if (!marks.count(id) || k.at > marks[id].at) marks[id] = k; }
    for (auto& [j, n] : all) {
        if (j->contains("covers") && (*j)["covers"].is_object()) for (auto& [k, c] : (*j)["covers"].items()) { int64_t at = val<int64_t>(c, "at", 0); seq = std::max(seq, at); if (c.is_object() && (!covers.count(k) || at > val<int64_t>(covers[k], "at", 0))) covers[k] = c; }
        if (j->contains("sgdb") && (*j)["sgdb"].is_object()) { int64_t at = val<int64_t>((*j)["sgdb"], "at", 0); seq = std::max(seq, at); if (at > sgAt) { sgAt = at; sgKey = val<string>((*j)["sgdb"], "key", ""); } }
    }
    std::set<string> seen; // remoção de dispositivo interrompida no meio: a versão está em dois diários
    for (auto& [j, n] : all) if (j->contains("revs") && (*j)["revs"].is_array()) for (auto& r : (*j)["revs"]) { Rev v = toRev(r); if (!seen.insert(v.id).second) continue; v.device = val<string>(r, "by", n); if (marks.count(v.id)) v.mark = marks[v.id]; seq = std::max(seq, v.seq); string k = v.emu + "/" + v.game; known.insert(k + "#" + v.hash); if (!v.mark.deleted) items[k].push_back(v); }
    for (auto& [k, v] : items) std::sort(v.begin(), v.end(), [](const Rev& a, const Rev& b) { return a.seq != b.seq ? a.seq > b.seq : a.id > b.id; });
}
void Engine::scanAll() { locals.clear(); errs.clear(); for (auto& e : cfg.emus) if (e.enabled) { progress("Lendo saves do " + e.name); try { locals[e.id] = scan(e); } catch (const Error& x) { errs[e.id] = x.what(); locals.erase(e.id); } } }
void Engine::refresh() { progress("Abrindo o cofre"); open(); scanAll(); }
void Engine::openVault() { progress("Abrindo o cofre"); open(); }
void Engine::scanEmu(const Emulator& e) { progress("Lendo saves do " + e.name); errs.erase(e.id); try { locals[e.id] = scan(e); } catch (const Error& x) { errs[e.id] = x.what(); locals.erase(e.id); } }
void Engine::rescan(const string& id) { if (auto e = emu(id)) { Emulator c = *e; scanEmu(c); } }
// Cópia do cofre e do que foi lido no cartão, para a lista aparecer na hora na próxima abertura.
// Não guarda senha nem token: só um resumo de qual cofre é, para não misturar cofres.
static string tagOf(const string& w) { return sha256hex(w.data(), w.size()).substr(0, 16); }
void Engine::saveCache() {
    if (vaultId.empty()) return; json j = {{"place", tagOf(place)}, {"vault", vaultId}, {"me", me}, {"journals", json::array()}, {"locals", json::object()}, {"errors", errs}};
    for (auto& o : journals) j["journals"].push_back(o.raw);
    for (auto& [e, ls] : locals) { json m = json::object(); for (auto& [k, l] : ls) { json fs = json::array(); for (auto& f : l.files) fs.push_back({f.rel, f.size, f.mtime}); m[k] = {{"t", l.title}, {"h", l.hash}, {"i", l.icon}, {"s", l.size}, {"a", l.savedAt}, {"f", fs}}; } j["locals"][e] = m; }
    string t = j.dump(-1, ' ', false, json::error_handler_t::replace); try { writeFile(dir + "/cofre.json", t.data(), t.size()); } catch (const Error&) {} saveHashes();
}
bool Engine::loadCache() {
    json j = readSafe(dir + "/cofre.json"); if (!j.is_object() || val<string>(j, "place", "") != tagOf(place) || val<string>(j, "vault", "").empty() || !j["me"].is_object()) return false;
    try { vaultId = j["vault"]; me = j["me"]; journals.clear(); for (auto& r : j["journals"]) { Journal o; o.raw = r; o.id = val<string>(r, "id", ""); o.name = val<string>(r, "name", "?"); journals.push_back(o); }
        locals.clear(); errs.clear(); std::set<string> on; for (auto& e : cfg.emus) if (e.enabled) on.insert(e.id);
        for (auto& [e, m] : j["locals"].items()) if (on.count(e)) { auto& ls = locals[e]; for (auto& [k, l] : m.items()) { Local x; x.key = k; x.title = val<string>(l, "t", k); x.hash = val<string>(l, "h", ""); x.icon = val<string>(l, "i", ""); x.size = val<int64_t>(l, "s", 0); x.savedAt = val<int64_t>(l, "a", 0); for (auto& f : l["f"]) if (f.is_array() && f.size() == 3) x.files.push_back({f[0], f[1], f[2]}); ls[k] = x; } }
        if (j["errors"].is_object()) for (auto& [e, v] : j["errors"].items()) if (on.count(e) && v.is_string()) errs[e] = v;
        merge(); return true; } catch (const json::exception&) { vaultId.clear(); return false; }
}
void Engine::testConnection() { open(); }
State Engine::compare(const string& k, const string& l) {
    auto i = items.find(k); if (i == items.end() || i->second.empty()) return LocalOnly; if (l.empty()) return CloudOnly; string h = i->second[0].hash, b = baseHash(k);
    if (l == h) return Synced; if (b == h) return LocalNewer; if (b == l || (b.empty() && known.count(k + "#" + l))) return CloudNewer; return Conflict;
}
Model Engine::model() {
    Model m; m.tall = tall(); m.emuErrors = errs; m.warnings = warns; std::set<std::pair<string, string>> keys;
    for (auto& [e, ls] : locals) for (auto& [k, l] : ls) keys.insert({e, k}); for (auto& [k, v] : items) { auto s = k.find('/'); keys.insert({k.substr(0, s), k.substr(s + 1)}); }
    for (auto& p : presets()) m.emuNames[p.id] = p.name;
    auto own = [](const json& j) { int n = 0; if (j.contains("revs") && j["revs"].is_array()) for (auto& r : j["revs"]) n += !r.contains("by"); return n; }; // sem contar as herdadas de dispositivos removidos
    auto named = [&](const json& j, const char* k) { if (j.contains(k) && j[k].is_array()) for (auto& e : j[k]) { string id = val<string>(e, "id", ""); m.emuKinds[id] = val<string>(e, "kind", "files"); if (!m.emuNames.count(id)) m.emuNames[id] = val<string>(e, "name", id); } };
    m.covers = !sgKey.empty(); m.coverKey = sgKey; m.devices.push_back({cfg.deviceId, cfg.deviceName, val<int64_t>(me, "updated", 0), true, own(me)});
    for (auto& j : journals) { m.devices.push_back({j.id, j.name, val<int64_t>(j.raw, "updated", 0), false, own(j.raw)}); named(j.raw, "emulators"); } named(me, "more"); for (auto& j : journals) named(j.raw, "more");
    for (auto& e : cfg.emus) m.emuNames[e.id] = e.name;
    for (auto& [e, k] : keys) {
        Item i; i.emu = e; i.key = i.title = k; string id = i.id(); const Local* l = nullptr; auto le = locals.find(e); i.here = le != locals.end(); if (i.here) { auto f = le->second.find(k); if (f != le->second.end()) l = &f->second; }
        i.state = compare(id, l ? l->hash : ""); auto r = items.find(id); if (r != items.end()) i.revs = r->second;
        string ci = dir + "/icons/" + e + "_" + slug(k) + ".png"; if (!i.revs.empty()) i.title = i.revs[0].title; if (exists(ci)) i.icon = ci;
        for (auto& v : i.revs) v.here = l && l->hash == v.hash;
        if (l) { i.hasLocal = true; i.localAt = l->savedAt; i.localSize = l->size; if (l->title != l->key) i.title = l->title; if (!l->icon.empty()) i.icon = l->icon; if (i.state == Synced) { i.localAt = i.revs[0].savedAt; setBase(id, l->hash); } }
        else if (i.icon.empty() && !i.revs.empty() && !noNet) for (auto& v : i.revs) if (!v.icon.empty()) { Bytes b; try { if (get(v.icon, b) && b.size() < (1 << 20)) { writeFile(ci, b.data(), b.size()); i.icon = ci; } } catch (const Error&) {} break; }
        if (l && !l->icon.empty()) i.saveIcon = l->icon; else if (exists(ci)) i.saveIcon = ci; // imagem que o próprio jogo grava
        i.coverName = coverName(id); string cv = coverFor(id); if (!cv.empty()) i.icon = cv;
        m.items.push_back(i);
    }
    auto nw = [](const Item& i) { return std::max(i.localAt, i.revs.empty() ? 0 : i.revs[0].savedAt); }; std::sort(m.items.begin(), m.items.end(), [&](const Item& a, const Item& b) { return nw(a) != nw(b) ? nw(a) > nw(b) : a.id() < b.id(); });
    return m;
}
static string clean(string s) { string o; for (size_t i = 0; i < s.size(); i++) { unsigned char c = s[i]; if ((c & 0xC0) == 0x80) continue; o += isalnum(c) && c < 128 ? (char)c : (c < 128 && strchr(" -_()[]", c)) ? (char)c : '_'; } if (o.size() > 80) o.resize(80); while (!o.empty() && o.back() == ' ') o.pop_back(); while (!o.empty() && o[0] == ' ') o.erase(0, 1); return o; }
string cleanName(const string& s) { return clean(s); }
void Engine::pushInner(const string& en, const string& key, bool autoBak) {
    auto e = emu(en); if (!e || !locals.count(en) || !locals[en].count(key)) throw Error("não há save deste jogo no Switch"); auto& l = locals[en][key]; string k = en + "/" + key;
    Bytes z = pack(*e, l); Rev r; r.createdAt = nowMs(); r.id = std::to_string(r.createdAt) + "-" + newId(4); r.seq = seq + 1; r.emu = en; r.game = key; r.title = l.title; r.hash = l.hash; r.files = l.files.size(); r.savedAt = l.savedAt; r.autoBak = autoBak; for (auto& f : l.files) r.size += f.size;
    string d = "saves/" + clean(en) + "/" + (l.title == key ? clean(key) : clean(l.title) + " [" + clean(key) + "]");
    for (auto& o : items[k]) { d = dirName(o.blob); if (r.icon.empty()) r.icon = o.icon; if (o.hash == r.hash) r.blob = o.blob; }
    if (r.blob.empty()) { time_t t = r.createdAt / 1000; tm g{}; localtime_r(&t, &g); char b[32]; strftime(b, 32, "%Y-%m-%d_%H-%M-%S", &g); r.blob = d + "/" + b + "_" + clean(cfg.deviceName) + "_" + r.id.substr(r.id.size() - 4) + ".zip"; put(r.blob, z, true); }
    if (r.icon.empty() && !l.icon.empty()) try { Bytes i = readFile(l.icon); if (i.size() < (1 << 20)) { put(d + "/icon.png", i); r.icon = d + "/icon.png"; } } catch (const Error&) {} // imagem é enfeite
    add(r); if (!autoBak) { if (hold) newBases.push_back({k, r.hash}); else setBase(k, r.hash); }
}
void Engine::add(Rev r) { me["revs"].push_back(fromRev(r)); try { saveJournal(); } catch (...) { me["revs"].erase(me["revs"].size() - 1); throw; } merge(); }
Rev* Engine::find(const string& id) { for (auto& [k, v] : items) for (auto& r : v) if (r.id == id) return &r; return nullptr; }
void Engine::pullInner(const string& en, const string& key, const string& id) {
    auto e = emu(en); if (!e || !locals.count(en)) throw Error(en == "switch" ? "ative os jogos do Switch em Ajustes, Emuladores" : "escolha a pasta deste emulador primeiro");
    if (e->kind == "switch" && !locals[en].count(key)) throw Error("abra o jogo uma vez neste Switch, para ele criar o save; depois baixe daqui"); string k = en + "/" + key; Rev* f = id.empty() ? (items[k].empty() ? nullptr : &items[k][0]) : find(id);
    if (!f || f->emu != en || f->game != key) throw Error("versão não encontrada; atualize a lista"); Rev r = *f; Bytes z; if (!get(r.blob, z)) throw Error("o arquivo desta versão não está mais no cofre");
    auto files = unpack(e->kind, key, r.hash, z); auto li = locals[en].find(key); const Local* l = li == locals[en].end() ? nullptr : &li->second;
    if (l && l->hash != r.hash && std::none_of(items[k].begin(), items[k].end(), [&](const Rev& o) { return o.hash == l->hash; })) try { pushInner(en, key, true); } catch (const Error& x) { throw Error(string("não consegui guardar o save atual antes de trocar, então parei: ") + x.what()); }
    if (e->kind == "switch") replaceNative(*e, key, files); else replace(*e, l, files); setBase(k, r.hash);
    if (items[k][0].hash != r.hash) { Rev n = r; n.createdAt = nowMs(); n.id = std::to_string(n.createdAt) + "-" + newId(4); n.seq = seq + 1; n.restoredFrom = r.id; n.autoBak = false; add(n); }
    locals[en] = scan(*e);
}
void Engine::setMarks(const vector<string>& ids, std::function<void(Mark&)> fn) {
    std::set<string> blobs; for (auto& id : ids) { Rev* r = find(id); if (!r) throw Error("versão não encontrada; atualize a lista"); Mark m = r->mark; fn(m); m.at = ++seq; json j = {{"at", m.at}}; if (m.deleted) { j["deleted"] = true; blobs.insert(r->blob); } if (m.pinned) j["pinned"] = true; if (!m.note.empty()) j["note"] = m.note; me["marks"][id] = j; }
    merge(); for (auto& [k, v] : items) for (auto& r : v) blobs.erase(r.blob); for (auto& b : blobs) if (starts(b, "saves/")) trash.push_back(b); saveJournal(); // os zips só somem depois que o diário está salvo
}
void Engine::mark(const string& id, std::function<void(Mark&)> f, bool del) { open(); Rev* r = find(id); if (!r) throw Error("versão não encontrada; atualize a lista"); if (del && items[r->emu + "/" + r->game][0].id == id) throw Error("esta é a versão atual; torne outra a atual antes de apagar"); setMarks({id}, [&](Mark& m) { if (f) f(m); if (del) m.deleted = true; }); }
void Engine::prune(const string& k) { if (cfg.keep <= 0) return; vector<string> ids; auto& v = items[k]; for (size_t i = cfg.keep; i < v.size(); i++) if (!v[i].mark.pinned) ids.push_back(v[i].id); if (!ids.empty()) setMarks(ids, [](Mark& m) { m.deleted = true; }); }
// Só relê o cofre e o emulador do jogo: os outros não importam para esta troca.
void Engine::push(const string& e, const string& k) { openVault(); rescan(e); progress("Enviando o save"); pushInner(e, k, false); prune(e + "/" + k); }
void Engine::pull(const string& e, const string& k, const string& r) { openVault(); rescan(e); progress("Baixando o save"); pullInner(e, k, r); }
// Tira outro dispositivo do cofre sem perder nada: versões, anotações e capas dele passam para o diário deste Switch.
void Engine::removeDevice(const string& id) {
    open(); if (id == cfg.deviceId) throw Error("este é o próprio Switch"); string file = "devices/" + id + ".json";
    auto it = std::find_if(journals.begin(), journals.end(), [&](const Journal& j) { return j.id == id; }); if (it == journals.end()) throw Error("este dispositivo não está mais no cofre; atualize a lista");
    json d = it->raw; string name = it->name;
    for (int t = 0;; t++) {
        std::set<string> have; for (auto& r : me["revs"]) have.insert(val<string>(r, "id", ""));
        if (d["revs"].is_array()) for (auto r : d["revs"]) if (!have.count(val<string>(r, "id", ""))) { if (!r.contains("by")) r["by"] = name; me["revs"].push_back(r); }
        for (const char* k : {"marks", "covers"}) { if (!me[k].is_object()) me[k] = json::object(); if (d[k].is_object()) for (auto& [x, m] : d[k].items()) if (!me[k].contains(x) || val<int64_t>(m, "at", 0) > val<int64_t>(me[k][x], "at", 0)) me[k][x] = m; }
        if (d["sgdb"].is_object() && (!me["sgdb"].is_object() || val<int64_t>(d["sgdb"], "at", 0) > val<int64_t>(me["sgdb"], "at", 0))) me["sgdb"] = d["sgdb"];
        if (!me["more"].is_array()) me["more"] = json::array(); for (const char* k : {"emulators", "more"}) if (d[k].is_array()) for (auto& e : d[k]) { string eid = val<string>(e, "id", ""); if (std::none_of(me["more"].begin(), me["more"].end(), [&](const json& o) { return val<string>(o, "id", "") == eid; })) me["more"].push_back(e); }
        saveJournal(); Bytes b; if (!get(file, b)) break; json now = json::parse(b.begin(), b.end(), nullptr, false); if (!now.is_object()) throw Error("não consegui conferir o diário do dispositivo; tente de novo");
        if (val<int64_t>(now, "updated", 0) == val<int64_t>(d, "updated", 0) && now["revs"].size() == d["revs"].size()) { del(file); break; } // ele pode ter enviado algo enquanto isso
        d = now; if (t > 3) throw Error("este dispositivo está sincronizando agora; tente de novo daqui a pouco");
    }
    journals.erase(std::find_if(journals.begin(), journals.end(), [&](const Journal& j) { return j.id == id; })); merge();
}
void Engine::setCoverKey(const string& key) { searchCoversWith(key, "zelda"); open(); me["sgdb"] = {{"key", key}, {"at", ++seq}}; saveJournal(); merge(); }
Result Engine::syncAll(bool fresh, std::function<void(const string&)> onItem) {
    auto isNative = [&](const string& id) { auto e = emu(id); return e && e->kind == "switch"; };
    if (!fresh) refresh(); Result r; struct Job { string e, k; State s; }; vector<Job> js;
    for (auto& [e, ls] : locals) { std::set<string> ks; for (auto& [k, l] : ls) ks.insert(k); for (auto& [k, v] : items) if (starts(k, (e + "/").c_str()) && !v.empty()) ks.insert(k.substr(e.size() + 1)); for (auto& k : ks) js.push_back({e, k, compare(e + "/" + k, ls.count(k) ? ls[k].hash : "")}); }
    js.erase(std::remove_if(js.begin(), js.end(), [&](const Job& j) { if (j.s == Conflict) r.conflicts++; return j.s == Synced || j.s == Conflict || (j.s == CloudOnly && (!baseHash(j.e + "/" + j.k).empty() || isNative(j.e))); }), js.end()); // jogo do Switch sem save aqui: nada a fazer até ele ser aberto
    auto up = [](const Job& j) { return j.s == LocalNewer || j.s == LocalOnly; }; std::stable_partition(js.begin(), js.end(), up); // primeiro os envios, anotados numa gravação só
    int n = 0; hold = true; struct Off { Engine& e; ~Off() { e.hold = false; } } off{*this}; newBases.clear();
    auto done = [&] { if (!hold) return; flush(); };
    for (auto& j : js) {
        if (!up(j)) done();
        progress(std::to_string(++n) + " de " + std::to_string(js.size()));
        try { if (up(j)) { pushInner(j.e, j.k, false); r.sent++; prune(j.e + "/" + j.k); } else { pullInner(j.e, j.k, ""); r.received++; } }
        catch (const Error& x) { r.errors.push_back(j.k + ": " + x.what()); }
        if (onItem) { if (!up(j)) done(); onItem(j.e + "/" + j.k); } // a tela libera este jogo
    }
    done(); return r;
}

// ---------- emuladores conhecidos ----------
// Para adicionar outro, basta uma linha. O id precisa ser igual ao do PC (pc/core/presets.go).
const vector<Preset>& presets() {
    static const vector<Preset> p = {
        {"switch", "Jogos do Switch", "switch", {}},
        {"ppsspp", "PPSSPP", "psp", {"/switch/ppsspp-nx/PSP/SAVEDATA", "/switch/ppsspp/config/ppsspp/PSP/SAVEDATA", "/switch/ppsspp/PSP/SAVEDATA", "/switch/PPSSPP/PSP/SAVEDATA", "/retroarch/cores/savefiles/PPSSPP/PSP/SAVEDATA", "/PSP/SAVEDATA"}},
        {"ppsspp-states", "PPSSPP save states", "psp", {"/switch/ppsspp-nx/PSP/PPSSPP_STATE", "/switch/ppsspp/config/ppsspp/PSP/PPSSPP_STATE", "/switch/ppsspp/PSP/PPSSPP_STATE"}},
        {"retroarch", "RetroArch", "files", {"/retroarch/cores/savefiles", "/retroarch/saves"}},
        {"duckstation", "DuckStation", "files", {}}, {"pcsx2", "PCSX2", "files", {}}, {"dolphin-gc", "Dolphin (GameCube)", "single", {}}, {"melonds", "melonDS", "files", {}}, {"mgba", "mGBA", "files", {}},
    };
    return p;
}
static void hunt(const string& d, int depth, vector<string>& o) { if (depth < 0) return; try { for (auto& e : listDir(d)) if (e.dir && e.name[0] != '.') { string p = d + "/" + e.name; if (lower(e.name) == "savedata" && lower(baseName(d)) == "psp") o.push_back(p); else hunt(p, depth - 1, o); } } catch (const Error&) {} }
vector<string> findFolders(const Preset& p) {
    vector<string> o; for (auto& c : p.paths) if (isDir(sdRoot + c)) o.push_back(sdRoot + c);
    if (p.id == "ppsspp") { vector<string> h; for (const char* d : {"/switch", "/retroarch/cores/savefiles", "/PSP", "/emulators"}) if (isDir(sdRoot + d)) hunt(sdRoot + d, 4, h); for (auto& x : h) if (std::none_of(o.begin(), o.end(), [&](const string& y) { return lower(y) == lower(x); })) o.push_back(x); }
    return o;
}
}
