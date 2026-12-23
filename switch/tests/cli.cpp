// Roda o núcleo do Switch no PC, para testar contra o programa do PC sem precisar do console.
#include "../src/core.hpp"
#include <cstdio>
#include <cstdlib>
using namespace core;
int main(int c, char** v) {
    netInit(); string cmd = v[2]; if (auto d = getenv("ST_FAKE_DRIVE")) { googleApi = googleAuth = d; sgdbApi = string(d) + "/api/v2"; }
    try {
        if (cmd == "crash") { // v[3]=pasta: derruba a troca em cada passo
            for (int step = 1; step <= 7; step++) {
                string d = string(v[3]) + "/t" + std::to_string(step); Emulator e{"p", "p", "psp", d, true};
                auto wr = [&](string f, string s) { mkdirs(d + "/ULUS10041" + f.substr(0, 1)); writeFile(d + "/ULUS10041" + f, s.data(), s.size()); };
                for (string f : {"A/1", "A/2", "B/n"}) wr(f, "novo" + f); auto a = scan(e)["ULUS10041"]; auto z = pack(e, a); auto nf = unpack("psp", "ULUS10041", a.hash, z);
                removeTree(d + "/ULUS10041B"); for (string f : {"A/1", "A/2", "C/v"}) wr(f, "velho" + f); auto o = scan(e)["ULUS10041"];
                int n = 0; crashHook = [&] { if (++n == step) throw 1; }; try { replace(e, &o, nf); } catch (int) {} crashHook = [] {};
                string h = scan(e)["ULUS10041"].hash; if (h != (step == 7 ? a.hash : o.hash)) { printf("passo %d: MISTURADO\n", step); return 1; }
                for (auto& x : listDir(d)) if (x.name[0] == '.') { printf("sobra %s\n", x.name.c_str()); return 1; }
            }
            puts("ok"); return 0;
        }
        Engine g(v[1]);
        if (cmd == "conf") { g.cfg.mode = "pc"; g.cfg.url = v[3]; g.cfg.pass = v[4]; g.cfg.emus = {{"ppsspp", "PPSSPP", "psp", v[5], true}}; g.saveConfig(); return 0; }
        if (cmd == "login") { // pega os dados do cliente no PC e faz o login por código
            string id, sec; if (!Engine::googleFromPc(v[3], v[4], id, sec)) { puts("PC sem Drive"); return 1; } auto d = googleStart(id); string t; bool slow; int slows = 0; while (t.empty()) { t = googlePoll(id, sec, d.device, slow); slows += slow; }
            g.cfg.mode = "gdrive"; g.cfg.gId = id; g.cfg.gSecret = sec; g.cfg.gRefresh = t; g.cfg.emus = {{"ppsspp", "PPSSPP", "psp", v[5], true}}; g.saveConfig(); printf("%s %d\n", d.code.c_str(), slows); return 0; }
        if (cmd == "find") { for (auto& f : Engine::discover()) printf("%s %s:%d\n", f.name.c_str(), f.host.c_str(), f.port); return 0; }
        if (cmd == "sync") { auto r = g.syncAll(); printf("enviados %d baixados %d conflitos %d\n", r.sent, r.received, r.conflicts); for (auto& e : r.errors) puts(e.c_str()); return r.errors.size(); }
        if (cmd == "name") { printf("%s\n", coverQuery(v[3]).c_str()); return 0; }
        if (cmd == "best") { vector<std::pair<int64_t, string>> l; for (int i = 4; i < c; i++) l.push_back({i, v[i]}); printf("%d\n", bestGame(v[3], l)); return 0; }
        if (cmd == "covers") { g.refresh(); printf("%d\n", g.fetchCovers([] { return false; })); for (auto& i : g.model().items) printf("%s %d\n", i.key.c_str(), i.icon.size() > 4 && i.icon.substr(i.icon.size() - 4) == ".img"); return 0; }
        if (cmd == "choices") { g.refresh(); auto l = g.searchCovers(v[3]); for (auto& [i, n] : l) printf("%d %s\n", (int)i, n.c_str()); for (auto& u : g.coverChoices(l.at(0).first, true)) puts(u.c_str()); return 0; }
        if (cmd == "pick") { g.refresh(); g.pickCover(v[3], atoi(v[4]), v[5], string(v[6]) == "v", v[7]); return 0; }
        if (cmd == "drop") { g.refresh(); g.dropCover(v[3]); return 0; }
        if (cmd == "update") { updateBase = v[3]; auto u = latestUpdate(); if (!newer(u.version, v[4])) { puts("em dia"); return 0; } downloadUpdate(u, v[5], [](int) {}); printf("%s %d\n", u.version.c_str(), swapUpdate(v[5])); return 0; }
        if (cmd == "native") { g.cfg.emus = {{"switch", "Jogos do Switch", "switch", v[3], true}}; g.saveConfig(); return 0; } // só os jogos do console, do usuário v[3]
        if (cmd == "users") { for (auto& u : nativeUsers()) printf("%s %s\n", u.id.c_str(), u.name.c_str()); return 0; }
        if (cmd == "npush") { g.push("switch", v[3]); return 0; }
        if (cmd == "npull") { g.pull("switch", v[3], c > 4 ? v[4] : ""); return 0; }
        if (cmd == "push") { g.push("ppsspp", v[3]); return 0; }
        if (cmd == "pull") { g.pull("ppsspp", v[3], c > 4 ? v[4] : ""); return 0; }
        g.refresh(); auto m = g.model(); static const char* S[] = {"synced", "localNewer", "cloudNewer", "localOnly", "cloudOnly", "conflict"};
        for (auto& i : m.items) { printf("%s %s %zu %s\n", i.key.c_str(), S[i.state], i.revs.size(), i.title.c_str()); if (cmd == "revs") for (auto& r : i.revs) printf("  %s %s\n", r.id.c_str(), r.device.c_str()); }
        for (auto& [e, x] : m.emuErrors) printf("! %s %s\n", e.c_str(), x.c_str());
    } catch (const Error& e) { printf("ERRO %s\n", e.what()); return 1; }
}
