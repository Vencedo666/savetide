// Núcleo do SaveTide para Switch. Segue exatamente as mesmas regras do programa do PC (pc/core).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include "json.hpp"

namespace core {
using std::string; using std::vector; using nlohmann::json;
typedef vector<uint8_t> Bytes;

struct Error : std::runtime_error { using runtime_error::runtime_error; };

// ---------- saves ----------
struct Emulator { string id, name, kind, path; bool enabled = true; };
struct File { string rel; int64_t size = 0, mtime = 0; };
struct Local { string key, title, hash, icon; vector<File> files; int64_t size = 0, savedAt = 0; };
struct NewFile { File f; Bytes data; };

bool classify(const string& kind, const string& rel, string& key);
bool safeRel(const string& rel);
std::map<string, Local> scan(const Emulator& e);
Bytes pack(const Emulator& e, Local& l);   // atualiza l.hash com o que foi realmente lido
vector<NewFile> unpack(const string& kind, const string& key, const string& hash, const Bytes& zip);
void replace(const Emulator& e, const Local* old, const vector<NewFile>& files);
void recover(const string& root);
string sfoTitle(const Bytes& b);
string sha256hex(const void* d, size_t n);

// ---------- arquivos ----------
bool isDir(const string& p);
bool exists(const string& p);
void mkdirs(const string& p);
Bytes readFile(const string& p);            // lança Error
void writeFile(const string& p, const void* d, size_t n);
void removeTree(const string& p);
struct Entry { string name; bool dir; };
vector<Entry> listDir(const string& p);

// ---------- cofre ----------
struct Mark { bool deleted = false, pinned = false; string note; int64_t at = 0; };
struct Rev {
    string id, emu, game, title, hash, blob, icon, restoredFrom;
    int64_t seq = 0, size = 0, savedAt = 0, createdAt = 0; int files = 0; bool autoBak = false;
    string device; Mark mark; bool here = false;
};
enum State { Synced, LocalNewer, CloudNewer, LocalOnly, CloudOnly, Conflict };

struct Item {
    string emu, key, title, icon, saveIcon, coverName; State state = Synced; bool hasLocal = false, here = false;
    int64_t localAt = 0, localSize = 0; vector<Rev> revs;
    string id() const { return emu + "/" + key; }
};
struct Device { string id, name; int64_t updated; bool me; int sent; };
struct Result { int sent = 0, received = 0, conflicts = 0; vector<string> errors; };
struct Config {
    string deviceId, deviceName = "Switch", mode, url, user, pass, gId, gSecret, gRefresh, theme = "mare", thumb = "v", lang; // thumb: v = capa em pé, h = deitada, save = imagem do save
    // mode: gdrive, pc ou webdav
    vector<Emulator> emus; int keep = 20, volume = 40; bool music = true, motion = true, confirm = true, syncOnOpen = false, updates = true, bigText = false, abc = false; // abc: lista em ordem alfabética
    bool connected() const { return mode == "gdrive" ? !gRefresh.empty() : !url.empty(); }
};
struct Model { bool tall = false, covers = false; string coverKey; vector<Item> items; vector<Device> devices; std::map<string, string> emuNames, emuKinds, emuErrors; vector<string> warnings; };
// ---------- rede ----------
struct Request { string method, url, user, pass, bearer, type, depth; const Bytes* body = nullptr; long timeout = 120; bool follow = false; std::function<void(int64_t, int64_t)> progress; }; // follow: segue redirecionamentos, em conexão própria
struct Reply { int code = 0; Bytes body; string location; string text() const { return string(body.begin(), body.end()); } };
struct NetError : Error { bool unreachable; NetError(const string& m, bool u) : Error(m), unreachable(u) {} };
Reply request(const Request& r);             // lança NetError se não houver resposta

// Google Drive direto (gdrive.cpp). Mesmo formato do PC (pc/core/gdrive.go).
extern string googleApi, googleAuth;
struct DeviceCode { string device, code, url; int interval = 5, expires = 1800; };
DeviceCode googleStart(const string& id);
string googlePoll(const string& id, const string& secret, const string& device, bool& slow); // "" = ainda não autorizou
bool googleFromJson(const string& text, string& id, string& secret); // aceita o arquivo baixado do Google
string pathTag(const string& p);
class Drive {
public:
    Drive(const Config& c, string idsFile) : id(c.gId), secret(c.gSecret), refresh(c.gRefresh), me(c.deviceId), file(std::move(idsFile)) {}
    vector<string> list(const string& d); bool get(const string& p, Bytes& out); void put(const string& p, const Bytes& b); void del(const string& p);
    void create(const string& p, const Bytes& b); // nome inédito: não procura antes
private:
    string id, secret, refresh, me, file, access; int64_t exp = 0, seen = 0; bool loaded = false; std::map<string, string> ids, tags; std::set<string> gone; Bytes head;
    void index(); bool alive(const string& fid);
    string token(); Reply call(const string& method, const string& url, const string& type = "", const Bytes* body = nullptr);
    vector<std::pair<string, string>> find(const char* key, const string& p); void remember(const string& p, const string& fid); string lookup(const string& p, bool create = false); string folder(const string& p);
};

// Atualização (update.cpp)
extern string updateBase;
struct Update { string version, sha; int64_t size = 0; std::map<string, string> notes; };
bool newer(const string& a, const string& b);
Update latestUpdate();
void downloadUpdate(const Update& u, const string& nro, std::function<void(int)> pct);
bool swapUpdate(const string& nro);

// SteamGridDB (covers.cpp)
extern string sgdbApi;
string coverQuery(const string& title);      // "" = não dá para saber que jogo é
int bestGame(const string& q, const vector<std::pair<int64_t, string>>& g);
string imageExt(const Bytes& b);
string cleanName(const string& s);
vector<std::pair<int64_t, string>> searchCoversWith(const string& key, const string& q);
vector<string> coverChoicesFor(const string& key, int64_t game, bool tall); // sem o motor: pode rodar em paralelo
string coverOptionAt(const string& dir, const string& url);
// Lembra o código de cada arquivo pelo tamanho e data: só relê o que mudou (hashes.json).
void loadHashes(const string& dir); void saveHashes();

struct Found { string name, host; int port; };

class Engine {
public:
    explicit Engine(string dir);
    Config cfg;
    string dir;
    std::function<void(const string&)> progress = [](const string&) {};
    void saveConfig();
    void refresh();                          // relê cofre e pastas
    // Abertura rápida: a cópia guardada no cartão aparece na hora; depois o cofre e cada emulador são conferidos.
    bool loadCache();                        // false = sem cópia deste cofre
    void saveCache();
    void openVault();                        // só o cofre (rede)
    void scanEmu(const Emulator& e);         // só um emulador (cartão)
    bool noNet = false;                      // model() sem baixar nada
    Model model();                           // cópia para a tela desenhar
    void push(const string& emu, const string& key);
    void pull(const string& emu, const string& key, const string& rev = "");
    Result syncAll(bool fresh = false, std::function<void(const string&)> onItem = {}); // fresh: cofre e pastas acabaram de ser lidos
    void removeDevice(const string& id);     // as versões dele passam para este Switch
    void setCoverKey(const string& key);     // testa e guarda a chave do SteamGridDB
    string coverKey() const { return sgKey; }
    void mark(const string& rev, std::function<void(Mark&)> f, bool del = false);
    void testConnection();
    vector<std::pair<string, string>> coverTodo(); // jogos ainda sem capa
    int fetchCovers(std::function<bool()> stop);   // devolve quantas achou
    // Escolha de capa à mão.
    bool hasCovers() const { return !sgKey.empty(); }
    vector<std::pair<int64_t, string>> searchCovers(const string& q);
    vector<string> coverChoices(int64_t game, bool tall);      // endereços das miniaturas
    string coverOption(const string& url);                     // baixa e devolve o arquivo local; "" = não veio
    void pickCover(const string& k, int64_t game, const string& name, bool tall, const string& url);
    void dropCover(const string& k);                           // volta para a imagem do save
    void clearOptions();
    string coverName(const string& k);                         // nome do jogo da capa atual, se houver
    bool tall() const { return cfg.thumb == "v" && (!sgKey.empty() || !covers.empty()); }
    static bool googleFromPc(const string& url, const string& code, string& id, string& secret); // false = o PC usa pasta, não Drive
    static vector<Found> discover();         // procura o programa do PC na rede
private:
    struct Journal { json raw; string id, name; int64_t updated = 0; vector<Rev> revs; std::map<string, Mark> marks; };
    string vaultId; json me; vector<Journal> journals; int64_t seq = 0;
    std::map<string, vector<Rev>> items; std::set<string> known;
    std::map<string, std::map<string, Local>> locals; std::map<string, string> errs; vector<string> warns;
    std::map<string, json> covers; string sgKey; void setCover(const string& k, json c); string coverFile(const string& p); string coverFor(const string& k); static bool val2(const json& j, const char* k);
    json bases; string place; string where(); std::set<string> made; std::unique_ptr<Drive> drive; Drive& gd();
    string baseHash(const string& k); void setBase(const string& k, const string& h);
    void open(); void merge(); void saveJournal(); void scanAll();
    State compare(const string& k, const string& local);
    const Emulator* emu(const string& id);
    void rescan(const string& emu);
    void pushInner(const string& emu, const string& key, bool autoBak);
    void pullInner(const string& emu, const string& key, const string& rev);
    bool hold = false, pending = false; vector<string> trash; vector<std::pair<string, string>> newBases; void flush(); // junta vários envios numa gravação só do diário
    void add(Rev r); void prune(const string& k); Rev* find(const string& id);
    void setMarks(const vector<string>& ids, std::function<void(Mark&)> f);
    int http(const string& method, const string& path, const Bytes* body, Bytes& out, long timeout = 120);
    vector<string> list(const string& d); bool get(const string& p, Bytes& out); void put(const string& p, const Bytes& b, bool fresh = false); void del(const string& p);
};

// Saves dos jogos do próprio Switch (native.cpp)
extern string nativeDir;
struct NativeUser { string id, name; };
vector<NativeUser> nativeUsers();                     // o último a jogar vem primeiro
std::map<string, Local> scanNative(const Emulator& e); // e.path = usuário
void replaceNative(const Emulator& e, const string& key, const vector<NewFile>& files);
string nativeHash(const vector<File>& f, const vector<string>& h);
size_t nativeLimit();                                 // maior save que cabe na memória deste modo de abertura
void nativeExit();
struct NativeMount { string root; NativeMount(const string& user, const string& key); ~NativeMount(); void commit(); NativeMount(const NativeMount&) = delete; };

struct Preset { string id, name, kind; vector<string> paths; };
const vector<Preset>& presets();
vector<string> findFolders(const Preset& p); // pastas que existem de verdade no cartão
string slug(const string& s);
int64_t nowMs();
void netInit(); void netExit();
extern string sdRoot;                        // "sdmc:" no console
extern std::function<void()> crashHook;      // só para testes
}
