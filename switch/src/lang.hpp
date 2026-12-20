// Idiomas. Os textos do programa são em português; a tradução vem de en.txt (o mesmo arquivo do PC).
// {0} aceita qualquer trecho; {0!} traduz também o trecho. Texto com \x02 na frente é nome próprio: não traduz.
#pragma once
#include <fstream>
#include <map>
#include <string>
#include <vector>
namespace lang {
using std::string; using std::vector;
struct Rule { vector<string> lit; vector<bool> deep; string out; size_t weight; };
inline bool english = false; inline std::map<string, string> exact, memo; inline vector<Rule> rules; inline void (*missing)(const string&) = nullptr;
inline void load(const string& file) {
    std::ifstream f(file); string l; while (std::getline(f, l)) { if (!l.empty() && l.back() == '\r') l.pop_back(); auto i = l.find(" => "); if (l.empty() || l[0] == '#' || i == string::npos) continue; string a = l.substr(0, i), b = l.substr(i + 4); if (a.find('{') == string::npos) { exact[a] = b; continue; }
        Rule r; r.out = b; r.weight = 0; size_t p = 0; while (true) { auto o = a.find('{', p); r.lit.push_back(a.substr(p, o == string::npos ? o : o - p)); r.weight += r.lit.back().size(); if (o == string::npos) break; auto c = a.find('}', o); r.deep.push_back(a[c - 1] == '!'); p = c + 1; } rules.push_back(r); }
    std::stable_sort(rules.begin(), rules.end(), [](const Rule& a, const Rule& b) { return a.weight > b.weight; }); // a regra mais específica primeiro
}
inline const string& raw(const string& s) { static thread_local string t; t = "\x02" + s; return t; }
inline string find(const string& s, int depth) {
    auto e = exact.find(s); if (e != exact.end()) return e->second; if (depth > 4) return s;
    for (auto& r : rules) { if (s.compare(0, r.lit[0].size(), r.lit[0])) continue; size_t p = r.lit[0].size(); vector<string> cap; bool ok = true;
        for (size_t k = 1; k < r.lit.size() && ok; k++) { auto& l = r.lit[k]; size_t q; if (k + 1 == r.lit.size()) { if (s.size() < p + l.size() || s.compare(s.size() - l.size(), l.size(), l)) { ok = false; break; } q = s.size() - l.size(); } else q = s.find(l, p); if (q == string::npos || q <= p) { ok = false; break; } cap.push_back(s.substr(p, q - p)); p = q + l.size(); } if (!ok) continue;
        for (size_t k = 0; k < cap.size(); k++) if (r.deep[k]) cap[k] = find(cap[k], depth + 1); string o; for (size_t i = 0; i < r.out.size(); i++) if (r.out[i] == '{' && i + 2 < r.out.size()) { size_t n = r.out[i + 1] - '0'; i = r.out.find('}', i); if (n < cap.size()) o += cap[n]; } else o += r.out[i]; return o; }
    if (missing) missing(s); return s;
}
inline string tr(const string& s) { if (!s.empty() && s[0] == 2) return s.substr(1); if (!english || s.empty()) return s; auto i = memo.find(s); if (i != memo.end()) return i->second; if (memo.size() > 3000) memo.clear(); return memo[s] = find(s, 0); }
}
