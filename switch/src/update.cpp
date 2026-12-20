// Atualização pelo GitHub. Mesmas regras de pc/core/update.go: endereço fixo no programa e arquivo só aceito com o SHA-256 certo.
#include <cstdio>
#include <cstring>
#include "core.hpp"
namespace core {
string updateBase = "https://github.com/Vencedo666/savetide/releases";
static bool parts(const string& v, int (&n)[3]) { int used = 0; return v.find_first_not_of("0123456789.") == string::npos && sscanf(v.c_str(), "%4d.%4d.%4d%n", &n[0], &n[1], &n[2], &used) == 3 && used == (int)v.size(); }
bool newer(const string& a, const string& b) { int x[3], y[3]; if (!parts(a, x) || !parts(b, y)) return false; for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i]; return false; }
static Reply fetch(const string& u, long timeout, std::function<void(int64_t, int64_t)> prog = {}) {
    Request q; q.method = "GET"; q.url = u; q.timeout = timeout; q.follow = true; q.progress = std::move(prog); Reply r;
    try { r = request(q); } catch (const NetError& e) { throw Error(string("sem resposta do GitHub: ") + e.what()); }
    if (r.code == 404) throw Error("ainda não há nenhuma versão publicada no GitHub"); if (r.code != 200) throw Error("o GitHub recusou (código " + std::to_string(r.code) + ")"); return r;
}
Update latestUpdate() {
    auto r = fetch(updateBase + "/latest/download/update.json", 15); json j = json::parse(r.body.begin(), r.body.end(), nullptr, false); Update u; int n[3];
    try { u.version = j.at("version").get<string>(); if (!parts(u.version, n)) throw Error(""); if (j.contains("notes")) for (auto& [k, v] : j["notes"].items()) if (v.is_string()) u.notes[k] = v; auto& f = j.at("files").at("savetide.nro"); u.size = f.at("size").get<int64_t>(); u.sha = f.at("sha256").get<string>(); } catch (const std::exception&) { throw Error("a informação da atualização está ilegível"); }
    return u;
}
void downloadUpdate(const Update& u, const string& nro, std::function<void(int)> pct) { // deixa o arquivo conferido em nro.new
    if (!exists(nro)) throw Error("não achei o savetide.nro no cartão; atualize copiando o arquivo"); if (u.size <= 0 || u.size > (100 << 20)) throw Error("a informação da atualização está ilegível");
    auto r = fetch(updateBase + "/download/v" + u.version + "/savetide.nro", 900, [&](int64_t d, int64_t) { pct((int)(std::min<int64_t>(d, u.size) * 100 / u.size)); });
    if ((int64_t)r.body.size() != u.size || r.body.size() < 20 || memcmp(&r.body[16], "NRO0", 4) || sha256hex(r.body.data(), r.body.size()) != u.sha) throw Error("a atualização veio incompleta ou alterada; nada foi trocado");
    writeFile(nro + ".new", r.body.data(), r.body.size());
}
bool swapUpdate(const string& nro) { // só depois de fechar o romfs, que lê de dentro do próprio .nro
    string o = nro + ".old", n = nro + ".new"; remove(o.c_str()); if (rename(nro.c_str(), o.c_str())) return false; if (rename(n.c_str(), nro.c_str())) { rename(o.c_str(), nro.c_str()); return false; } remove(o.c_str()); return true;
}
}
