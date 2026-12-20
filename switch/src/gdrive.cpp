// Google Drive direto do Switch, sem PC nem servidor no meio. Espelha pc/core/gdrive.go.
// Permissão "drive.file": só enxerga o que o próprio SaveTide criou, nunca o resto do Drive.
// Cada arquivo leva duas etiquetas (appProperties): stp = resumo do caminho, std = resumo da pasta.
#include <algorithm>
#include <set>
#include <unistd.h>
#include "core.hpp"
namespace core {
string googleApi = "https://www.googleapis.com", googleAuth = "https://oauth2.googleapis.com";
static const string SCOPE = "https://www.googleapis.com/auth/drive.file";
static const char* RELOGIN = "o Google pediu um novo login. Entre de novo em Ajustes, Conexão";
string pathTag(const string& p) { return sha256hex(p.data(), p.size()).substr(0, 32); }
static string enc(const string& s) { string o; char t[4]; for (unsigned char c : s) if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += c; else { snprintf(t, 4, "%%%02X", c); o += t; } return o; }
static string str(const json& j, const char* k) { return j.is_object() && j.contains(k) && j[k].is_string() ? j[k].get<string>() : ""; }
static int num(const json& j, const char* k, int d) { return j.is_object() && j.contains(k) && j[k].is_number_integer() ? j[k].get<int>() : d; }
static json parse(const Bytes& b) { return json::parse(b.begin(), b.end(), nullptr, false); }
static Bytes bytes(const string& s) { return Bytes(s.begin(), s.end()); }
static string parent(const string& p) { auto i = p.rfind('/'); return i == string::npos ? "" : p.substr(0, i); }
static string leaf(const string& p) { auto i = p.rfind('/'); return i == string::npos ? p : p.substr(i + 1); }

static json form(const string& path, const vector<std::pair<string, string>>& f) {
    string b; for (auto& [k, v] : f) b += (b.empty() ? "" : "&") + k + "=" + enc(v); Bytes body = bytes(b);
    Request q; q.method = "POST"; q.url = googleAuth + path; q.type = "application/x-www-form-urlencoded"; q.body = &body; q.timeout = 30; Reply r;
    try { r = request(q); } catch (const NetError& e) { throw Error(e.unreachable ? "o Google não respondeu. Confira o Wi-Fi." : e.what()); }
    json j = parse(r.body); if (!j.is_object()) throw Error("resposta inesperada do Google (código " + std::to_string(r.code) + ")"); return j;
}
static Error why(const json& j) {
    string e = str(j, "error"); if (e == "invalid_client" || e == "unauthorized_client") return Error("o Google não reconheceu o ID ou a chave. O tipo do cliente precisa ser TVs e dispositivos com entrada limitada");
    if (e == "access_denied") return Error("o acesso foi recusado na página do Google"); if (e == "expired_token" || e == "invalid_grant") return Error("o código venceu; tente de novo"); return Error("o Google recusou: " + e + " " + str(j, "error_description"));
}
DeviceCode googleStart(const string& id) { json j = form("/device/code", {{"client_id", id}, {"scope", SCOPE}}); DeviceCode d{str(j, "device_code"), str(j, "user_code"), str(j, "verification_url"), std::max(5, num(j, "interval", 5)), num(j, "expires_in", 1800)}; if (d.device.empty()) throw why(j); return d; }
string googlePoll(const string& id, const string& secret, const string& device, bool& slow) {
    json j = form("/token", {{"client_id", id}, {"client_secret", secret}, {"device_code", device}, {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"}}); string e = str(j, "error"); slow = e == "slow_down"; if (slow || e == "authorization_pending") return "";
    string t = str(j, "refresh_token"); if (t.empty()) throw why(j); if (!str(j, "scope").empty() && str(j, "scope").find(SCOPE) == string::npos) throw Error("faltou marcar a permissão do Google Drive na página do Google; tente de novo"); return t;
}
bool googleFromJson(const string& text, string& id, string& secret) { json j = json::parse(text, nullptr, false); if (!j.is_object()) return false; for (const char* k : {"installed", "web"}) if (j.contains(k)) { json i = j[k]; j = i; break; } id = str(j, "client_id"); secret = str(j, "client_secret"); return !id.empty() && !secret.empty(); }

string Drive::token() {
    if (!access.empty() && nowMs() < exp) return access; json j = form("/token", {{"client_id", id}, {"client_secret", secret}, {"refresh_token", refresh}, {"grant_type", "refresh_token"}});
    if (str(j, "error") == "invalid_grant") throw Error(RELOGIN); access = str(j, "access_token"); if (access.empty()) throw why(j); exp = nowMs() + (num(j, "expires_in", 3600) - 60) * 1000LL; return access;
}
Reply Drive::call(const string& method, const string& url, const string& type, const Bytes* body) {
    bool renewed = false; for (int t = 0;; t++) {
        Request q; q.method = method; q.url = url; q.type = type; q.body = body; q.bearer = token(); q.timeout = 180; Reply r;
        try { r = request(q); } catch (const NetError& e) { throw Error(e.unreachable ? "o Google Drive não respondeu. Confira o Wi-Fi." : e.what()); }
        if (r.code == 401) { if (renewed) throw Error(RELOGIN); renewed = true; access.clear(); continue; } string x = r.code >= 400 ? r.text() : "";
        if (r.code == 403 && x.find("storageQuotaExceeded") != string::npos) throw Error("seu Google Drive está sem espaço");
        if (r.code == 403 && x.find("accessNotConfigured") != string::npos) throw Error("ative a Google Drive API no seu projeto do Google Cloud e espere alguns minutos");
        if ((r.code == 429 || r.code >= 500 || (r.code == 403 && x.find("ateLimitExceeded") != string::npos)) && t < 4) { usleep(1000000u << t); continue; } // Google ocupado
        return r;
    }
}
static Error bad(const char* op, int c) { return Error(string("o Google Drive recusou ") + op + " (código " + std::to_string(c) + ")"); }
vector<std::pair<string, string>> Drive::find(const char* key, const string& p) { // nome, código; do mais antigo para o mais novo
    vector<std::pair<string, string>> o; string page; do {
        string u = googleApi + "/drive/v3/files?spaces=drive&pageSize=1000&orderBy=createdTime&fields=" + enc("nextPageToken,files(id,name)") + "&q=" + enc(string("appProperties has { key='") + key + "' and value='" + pathTag(p) + "' } and trashed = false"); if (!page.empty()) u += "&pageToken=" + enc(page);
        auto r = call("GET", u); json j = parse(r.body); if (r.code != 200 || !j.is_object() || !j.contains("files") || !j["files"].is_array()) throw bad("procurar", r.code); for (auto& f : j["files"]) if (!gone.count(str(f, "id"))) o.push_back({str(f, "name"), str(f, "id")}); page = str(j, "nextPageToken");
    } while (!page.empty()); return o;
}
// Os dois arquivos essenciais têm o código guardado no cartão: a busca do Google pode demorar a mostrar
// arquivos recém-criados, e perder o diário de vista criaria um histórico novo por engano.
void Drive::remember(const string& p, const string& fid) { ids[p] = fid; string j = "devices/" + me + ".json"; if (p != "savetide.json" && p != j) return; json k = json::object(); for (auto& e : {string("savetide.json"), j}) if (ids.count(e)) k[e] = ids[e]; string s = k.dump(); writeFile(file, s.data(), s.size()); }
bool Drive::alive(const string& f) { if (f.empty()) return false; auto r = call("GET", googleApi + "/drive/v3/files/" + enc(f) + "?fields=id,trashed"); if (r.code == 404) return false; if (r.code != 200) throw bad("abrir o cofre", r.code); json m = parse(r.body); return !(m.is_object() && m.contains("trashed") && m["trashed"] == true); }
// Lê de uma vez o código de todos os arquivos do SaveTide. Poupa uma busca por arquivo.
void Drive::index() {
    std::map<string, string> t; string page; do {
        string u = googleApi + "/drive/v3/files?spaces=drive&pageSize=1000&orderBy=createdTime&fields=" + enc("nextPageToken,files(id,name,appProperties)") + "&q=" + enc("trashed = false"); if (!page.empty()) u += "&pageToken=" + enc(page);
        auto r = call("GET", u); json j = parse(r.body); if (r.code != 200 || !j.is_object() || !j.contains("files") || !j["files"].is_array()) throw bad("procurar", r.code);
        for (auto& f : j["files"]) if (f.is_object() && f.contains("appProperties")) { string k = str(f["appProperties"], "stp"), i = str(f, "id"); if (!k.empty() && !gone.count(i)) t.emplace(k, i); } page = str(j, "nextPageToken"); // repetido? vale o mais antigo
    } while (!page.empty()); tags = t; seen = nowMs();
}
// Com create, confia na lista completa se ela acabou de ser lida.
string Drive::lookup(const string& p, bool create) {
    if (!loaded) { std::map<string, string> got; if (exists(file)) { json k = parse(readFile(file)); if (k.is_object()) for (auto& [n, v] : k.items()) if (v.is_string() && alive(v)) got[n] = v; } ids = got; loaded = true; }
    auto i = ids.find(p); if (i != ids.end()) return i->second;
    if (p != "savetide.json" && p != "devices/" + me + ".json") { string t = pathTag(p); if (!seen) index(); auto k = tags.find(t); if (k != tags.end()) return k->second; if (create && nowMs() - seen < 120000) return ""; }
    auto f = find("stp", p); if (f.empty()) return ""; remember(p, f[0].second); return f[0].second; // criado depois da lista, por outro dispositivo
}
string Drive::folder(const string& p) {
    string f = lookup(p + "/", true); if (!f.empty()) return f; json m = {{"name", "SaveTide"}, {"mimeType", "application/vnd.google-apps.folder"}, {"appProperties", {{"stp", pathTag(p + "/")}}}}; if (!p.empty()) { string up = folder(parent(p)); m["name"] = leaf(p); m["parents"] = json::array({up}); }
    Bytes b = bytes(m.dump()); auto r = call("POST", googleApi + "/drive/v3/files?fields=id", "application/json; charset=UTF-8", &b); f = str(parse(r.body), "id"); if (r.code != 200 || f.empty()) throw bad("criar pasta", r.code); remember(p + "/", f); return f;
}
vector<string> Drive::list(const string& d) { lookup("savetide.json"); vector<string> o; for (auto& [n, f] : find("std", d)) { if (std::find(o.begin(), o.end(), n) != o.end()) continue; if (!ids.count(d + "/" + n)) remember(d + "/" + n, f); o.push_back(n); } string m = me + ".json";
    if (d == "devices" && ids.count("devices/" + m) && std::find(o.begin(), o.end(), m) == o.end()) { if (alive(ids["devices/" + m])) o.push_back(m); else ids.erase("devices/" + m); } return o; } // recém-criado, ou removido do cofre por outro dispositivo
bool Drive::get(const string& p, Bytes& out) { if (p == "savetide.json" && !head.empty()) { out = head; return true; } string f = lookup(p); if (f.empty()) return false; auto r = call("GET", googleApi + "/drive/v3/files/" + enc(f) + "?alt=media"); if (r.code == 404) { ids.erase(p); tags.erase(pathTag(p)); return false; } if (r.code != 200) throw bad("baixar", r.code); out = std::move(r.body); if (p == "savetide.json") head = out; return true; }
void Drive::put(const string& p, const Bytes& b) {
    string f = lookup(p, true); if (f.empty()) return create(p, b); { auto r = call("PATCH", googleApi + "/upload/drive/v3/files/" + enc(f) + "?uploadType=media&fields=id", "application/octet-stream", &b); if (r.code != 200) throw bad("atualizar", r.code); }
}
void Drive::create(const string& p, const Bytes& b) {
    string f; const char* oct = "application/octet-stream"; string up = folder(parent(p)); string m = json({{"name", leaf(p)}, {"parents", json::array({up})}, {"appProperties", {{"stp", pathTag(p)}, {"std", pathTag(parent(p))}}}}).dump(); Reply r;
    if (b.size() <= 4u << 20) { const string sep = "savetide-7f3a91c2d4"; Bytes x = bytes("--" + sep + "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n" + m + "\r\n--" + sep + "\r\nContent-Type: " + oct + "\r\n\r\n"), e = bytes("\r\n--" + sep + "--\r\n"); x.insert(x.end(), b.begin(), b.end()); x.insert(x.end(), e.begin(), e.end()); r = call("POST", googleApi + "/upload/drive/v3/files?uploadType=multipart&fields=id", "multipart/related; boundary=" + sep, &x); }
    else { Bytes x = bytes(m); r = call("POST", googleApi + "/upload/drive/v3/files?uploadType=resumable&fields=id", "application/json; charset=UTF-8", &x); if (r.code == 200) { if (r.location.compare(0, googleApi.size() + 1, googleApi + "/")) throw Error("resposta inesperada do Google Drive"); string loc = r.location; r = call("PUT", loc, oct, &b); } }
    f = str(parse(r.body), "id"); if ((r.code != 200 && r.code != 201) || f.empty()) throw bad("enviar", r.code); remember(p, f);
}
// Vai para a lixeira do Drive: dá para recuperar por 30 dias.
void Drive::del(const string& p) { string f = lookup(p); if (f.empty()) return; Bytes b = bytes("{\"trashed\":true}"); auto r = call("PATCH", googleApi + "/drive/v3/files/" + enc(f) + "?fields=id", "application/json", &b); ids.erase(p); tags.erase(pathTag(p)); if (r.code != 200 && r.code != 404) throw bad("apagar", r.code); gone.insert(f); }
}
