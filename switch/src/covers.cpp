// Capas do SteamGridDB no Switch. Regras de nome iguais às de pc/core/covers.go.
// A chave vem do cofre (digitada uma vez no PC) e as capas baixadas voltam para ele.
#include <algorithm>
#include <cstring>
#include "core.hpp"
namespace core {
string sgdbApi = "https://www.steamgriddb.com/api/v2";
static string low(string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
static bool dig(char c) { return c >= '0' && c <= '9'; } static bool let(char c) { return c >= 'a' && c <= 'z'; }
static string squeeze(const string& s) { string o; for (char c : s) { if (strchr(" \t\r\n", c)) { if (!o.empty() && o.back() != ' ') o += ' '; } else o += c; } while (!o.empty() && o.back() == ' ') o.pop_back(); return o; }
static bool noGame(const string& t) { // cartões com vários jogos e códigos: não dá para saber o nome
    string l = low(t); auto st = [&](const char* p) { return l.compare(0, strlen(p), p) == 0; }; if (l == "tudo" || st("shared_card") || st("memcard") || (st("mcd") && l.size() > 3 && dig(l[3]))) return true;
    if (l.size() < 9 || !(let(l[0]) && let(l[1]) && let(l[2]) && let(l[3]))) return false; auto num = [&](size_t i, int n) { for (int k = 0; k < n; k++) if (i + k >= l.size() || !dig(l[i + k])) return false; return true; };
    return num(4, 5) || (strchr("-_ ", l[4]) && num(5, 5)) || (l[4] == '_' && num(5, 3) && l.size() > 10 && l[8] == '.' && num(9, 2));
}
string coverQuery(const string& title) {
    auto c = title.rfind('/'); string t = c == string::npos ? title : title.substr(c + 1); if (noGame(t)) return ""; t = squeeze(t); if (t.size() > 2 && t[t.size() - 2] == '_' && dig(t.back())) t.resize(t.size() - 2);
    string o; for (size_t i = 0; i < t.size(); i++) { const char *op = "([{", *cl = ")]}", *p = strchr(op, t[i]); size_t e; if (p && (e = t.find(cl[p - op], i)) != string::npos) { o += ' '; i = e; } else o += t[i]; }
    for (const char* s : {"™", "®", "©"}) for (size_t i; (i = o.find(s)) != string::npos;) o.erase(i, strlen(s));
    for (size_t i; (i = o.find("×")) != string::npos;) o.replace(i, strlen("×"), " x "); // HUNTER×HUNTER for (auto& x : o) if (x == '_') x = ' '; o = squeeze(o);
    auto i = o.find(", The"); if (i != string::npos) o = "The " + o.substr(0, i) + o.substr(i + 5); return o.size() < 2 ? "" : o;
}
static vector<string> words(const string& s) {
    static const std::map<string, string> N = {{"ii", "2"}, {"iii", "3"}, {"iv", "4"}, {"v", "5"}, {"vi", "6"}, {"vii", "7"}, {"viii", "8"}, {"ix", "9"}, {"x", "10"}, {"xi", "11"}, {"xii", "12"}, {"xiii", "13"}};
    string b; for (size_t i = 0; i < s.size(); i++) { unsigned char c = s[i]; if (c >= 'A' && c <= 'Z') b += c + 32; else if (let(c) || dig(c)) b += c; else if (c == '\'') ; else if (c == 0xC3 && i + 1 < s.size()) { unsigned char d = (unsigned char)s[++i] | 0x20; const char* m = "aaaaaa?ceeeeiiii?nooooo?ouuuu???"; if (d >= 0xA0 && d <= 0xBF && m[d - 0xA0] != '?') b += m[d - 0xA0]; } else if (c >= 0x80) b += c; else b += ' '; }
    vector<string> o; string w; for (char c : b + " ") if (c == ' ') { if (!w.empty()) { auto n = N.find(w); o.push_back(n == N.end() ? w : n->second); } w.clear(); } else w += c; return o;
}
int bestGame(const string& q, const vector<std::pair<int64_t, string>>& g) { // -1 = nenhum confiável; capa errada é pior que sem capa
    auto want = words(q); int best = -1; double score = 0; for (size_t i = 0; i < g.size(); i++) { auto have = words(g[i].second); if (have == want) return i;
        auto count = [](const vector<string>& a, const vector<string>& b, bool& ok) { int h = 0; for (auto& x : a) if (std::find(b.begin(), b.end(), x) != b.end()) h++; else if (dig(x[0])) ok = false; return h; }; bool ok = true; int h = count(want, have, ok); count(have, want, ok); double s = 2.0 * h / (want.size() + have.size() + 1); if (ok && s > score) { best = i; score = s; } }
    return score >= .6 ? best : -1;
}
static string enc(const string& s) { string o; char t[4]; for (unsigned char c : s) if (isalnum(c) || strchr("-_.~", c)) o += c; else { snprintf(t, 4, "%%%02X", c); o += t; } return o; }
static json ask(const string& key, const string& p) {
    Request q; q.method = "GET"; q.url = sgdbApi + p; q.bearer = key; q.timeout = 20; Reply r; try { r = request(q); } catch (const NetError& e) { throw Error("o SteamGridDB não respondeu"); }
    if (r.code == 401 || r.code == 403) throw Error("o SteamGridDB não aceitou a chave; confira se ela foi copiada inteira"); if (r.code == 404) return json::array(); json j = json::parse(r.body.begin(), r.body.end(), nullptr, false);
    if (r.code != 200 || !j.is_object() || !j.contains("data") || !j["data"].is_array()) throw Error("o SteamGridDB recusou (código " + std::to_string(r.code) + ")"); return j["data"];
}
string imageExt(const Bytes& b) { if (b.size() < 12) return ""; if (b[0] == 0xFF && b[1] == 0xD8) return ".jpg"; if (!memcmp(&b[0], "\x89PNG", 4)) return ".png"; if (!memcmp(&b[0], "GIF8", 4)) return ".gif"; return !memcmp(&b[0], "RIFF", 4) && !memcmp(&b[8], "WEBP", 4) ? ".webp" : ""; }
static bool host(const string& u) { string o = sgdbApi.substr(0, sgdbApi.find('/', 8) + 1); if (u.compare(0, o.size(), o) == 0) return true; if (u.compare(0, 8, "https://")) return false; auto e = u.find('/', 8); if (e == string::npos) return false; string h = u.substr(8, e - 8), d = ".steamgriddb.com"; return (h.size() > d.size() && h.find_first_of("@:\\?#") == string::npos && h.substr(h.size() - d.size()) == d) || u.compare(0, 37, "https://s3.amazonaws.com/steamgriddb/") == 0; }
// Opções de um formato, de qualquer tamanho: no formato pedido, depois as animadas, os banners largos (só deitada)
// e por fim as quadradas, que servem nos dois. Animada usa o arquivo inteiro: a miniatura delas pode vir parada.
template <class T> static T jv(const json& j, const char* k, T d) { try { auto i = j.find(k); if (i != j.end() && !i->is_null()) return i->get<T>(); } catch (const json::exception&) {} return d; }
static vector<string> grids(const string& key, int64_t game, bool tall, bool anim) {
    auto orient = [](int w, int h) { return h * 100 > w * 115 ? 'v' : w * 100 > h * 115 ? 'h' : 's'; }; char want = tall ? 'v' : 'h'; vector<string> out, sq; string g = std::to_string(game), q = "&nsfw=false&humor=false";
    auto add = [&](const json& l, bool animated, bool heroes) { for (auto& x : l) { if (!x.is_object()) continue; string u = animated ? jv<string>(x, "url", "") : jv<string>(x, "thumb", ""); if (u.empty() || !host(u)) continue; char o = orient(jv<int>(x, "width", 0), jv<int>(x, "height", 0)); if (o == want) out.push_back(u); else if (o == 's' && !heroes) sq.push_back(u); } };
    add(ask(key, "/grids/game/" + g + "?types=static" + q), false, false);
    try { if (anim) add(ask(key, "/grids/game/" + g + "?types=animated" + q), true, false); if (!tall) add(ask(key, "/heroes/game/" + g + "?types=static" + q), false, true); } catch (const Error&) {} // extras: sem eles, fica o que veio
    out.insert(out.end(), sq.begin(), sq.end()); return out;
}
static Bytes fetch(const string& u) {
    if (!host(u)) return {}; Request q; q.method = "GET"; q.url = u; q.timeout = 30; Reply r; try { r = request(q); } catch (const NetError&) { throw Error("a imagem do SteamGridDB não veio"); } if (r.code != 200 || r.body.size() > (16u << 20) || imageExt(r.body).empty()) return {}; return std::move(r.body);
}
static Bytes image(const string& key, int64_t game, bool tall) { auto g = grids(key, game, tall, false); return g.empty() ? Bytes() : fetch(g[0]); }
vector<std::pair<string, string>> Engine::coverTodo() { // jogo -> nome a buscar
    vector<std::pair<string, string>> o; if (sgKey.empty()) return o; std::map<string, string> t, byKey; for (auto& [e, ls] : locals) for (auto& [k, l] : ls) t[e + "/" + k] = l.title; for (auto& [k, v] : items) if (!v.empty() && !t.count(k)) t[k] = v[0].title;
    for (auto& [k, n] : t) if (!coverQuery(n).empty()) byKey[k.substr(k.find('/') + 1)] = n; // save states só têm o código: usa o nome do save normal
    for (auto& [k, n] : t) if (!covers.count(k)) { string q = coverQuery(n); if (q.empty()) { auto b = byKey.find(k.substr(k.find('/') + 1)); if (b != byKey.end()) q = coverQuery(b->second); } if (!q.empty()) o.push_back({k, q}); } return o;
}
vector<std::pair<int64_t, string>> searchCoversWith(const string& key, const string& q) {
    vector<std::pair<int64_t, string>> g; string s = q; std::replace(s.begin(), s.end(), '/', ' ');
    for (auto& x : ask(key, "/search/autocomplete/" + enc(s))) if (x.is_object() && x.contains("id") && x["id"].is_number_integer() && x.contains("name") && x["name"].is_string()) g.push_back({x["id"], x["name"]}); return g;
}
vector<std::pair<int64_t, string>> Engine::searchCovers(const string& q) { if (sgKey.empty()) throw Error("conecte o SteamGridDB em Ajustes, Capas"); return searchCoversWith(sgKey, q); }
vector<string> coverChoicesFor(const string& key, int64_t game, bool tall) { auto g = grids(key, game, tall, true); if (g.size() > 60) g.resize(60); return g; }
vector<string> Engine::coverChoices(int64_t game, bool tall) { return coverChoicesFor(sgKey, game, tall); }
static string optionFile(const string& dir, const string& u) { return dir + "/icons/opcoes/" + pathTag(u).substr(0, 24) + ".img"; }
string Engine::coverOption(const string& u) { return coverOptionAt(dir, u); }
string coverOptionAt(const string& dir, const string& u) { string f = optionFile(dir, u); if (exists(f)) return f; auto b = fetch(u); if (b.empty()) return ""; mkdirs(dir + "/icons/opcoes"); writeFile(f, b.data(), b.size()); return f; }
void Engine::clearOptions() { removeTree(dir + "/icons/opcoes"); }
string Engine::coverName(const string& k) { auto i = covers.find(k); return i != covers.end() && i->second.is_object() && i->second.contains("name") && i->second["name"].is_string() ? i->second["name"].get<string>() : ""; }
void Engine::pickCover(const string& k, int64_t game, const string& name, bool tall, const string& url) { // a outra orientação usa a primeira opção do mesmo jogo, como no PC
    json c = {{"game", game}, {"name", name}}; string d = "covers/" + cleanName(k.substr(0, k.find('/'))) + "/" + cleanName(k.substr(k.find('/') + 1)); string key = sgKey, f = optionFile(dir, url); Bytes mine = exists(f) ? readFile(f) : fetch(url); if (mine.empty()) throw Error("a imagem do SteamGridDB não veio");
    Bytes other = image(key, game, !tall); open(); progress("Guardando as capas");
    auto keep = [&](const char* s, const Bytes& m) { if (m.empty()) return; string p = d + "/" + s + "-" + pathTag(std::to_string(nowMs()) + k + s).substr(0, 10) + imageExt(m); put(p, m, true); writeFile(coverFile(p), m.data(), m.size()); c[s] = p; }; keep(tall ? "v" : "h", mine); keep(tall ? "h" : "v", other); setCover(k, c);
}
void Engine::dropCover(const string& k) { open(); setCover(k, {{"off", true}}); }
void Engine::setCover(const string& k, json c) { if (!me.contains("covers") || !me["covers"].is_object()) me["covers"] = json::object(); c["at"] = ++seq; me["covers"][k] = c; saveJournal(); merge(); }
int Engine::fetchCovers(std::function<bool()> stop) {
    auto todo = coverTodo(); int n = 0, i = 0; bool any = false; string err; if (!me.contains("covers") || !me["covers"].is_object()) me["covers"] = json::object();
    for (auto& [k, q] : todo) {
        if (stop()) break; progress("Buscando capas, " + std::to_string(++i) + " de " + std::to_string(todo.size()));
        try { json c = {{"none", true}}; auto g = searchCovers(q);
            int b = bestGame(q, g); if (b >= 0) { c = {{"game", g[b].first}, {"name", g[b].second}}; string d = "covers/" + cleanName(k.substr(0, k.find('/'))) + "/" + cleanName(k.substr(k.find('/') + 1)); bool got = false;
                for (auto& [s, tl] : {std::pair<const char*, bool>{"h", false}, {"v", true}}) { Bytes m = image(sgKey, g[b].first, tl); if (m.empty()) continue; string p = d + "/" + s + "-" + pathTag(std::to_string(nowMs()) + k + s).substr(0, 10) + imageExt(m); put(p, m, true); writeFile(coverFile(p), m.data(), m.size()); c[s] = p; got = true; }
                if (got) n++; else c["none"] = true; }
            c["at"] = ++seq; me["covers"][k] = c; any = true;
        } catch (const Error& e) { err = e.what(); break; }
    }
    if (any) { progress("Guardando as capas"); saveJournal(); merge(); } if (!err.empty()) throw Error(err); return n;
}
string Engine::coverFile(const string& p) { return dir + "/icons/" + pathTag(p).substr(0, 24) + ".img"; }
string Engine::coverFor(const string& k) { // caminho local da capa; baixa do cofre se preciso
    auto i = covers.find(k); if (cfg.thumb == "save" || i == covers.end()) return ""; auto& c = i->second; if (val2(c, "off")) return ""; auto s = [&](const char* n) { return c.contains(n) && c[n].is_string() ? c[n].get<string>() : string(); }; string p = s(cfg.thumb == "v" ? "v" : "h"); if (p.empty()) p = s(cfg.thumb == "v" ? "h" : "v"); if (p.empty()) return "";
    string f = coverFile(p); if (exists(f)) return f; if (noNet) return ""; try { Bytes b; if (get(p, b) && !imageExt(b).empty()) { writeFile(f, b.data(), b.size()); return f; } } catch (const Error&) {} return "";
}
bool Engine::val2(const json& j, const char* k) { return j.contains(k) && j[k] == true; }
}
