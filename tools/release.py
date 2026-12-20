"""Gera os arquivos de uma versão publicada no GitHub: SaveTide.exe, savetide.nro e update.json.
Uso: python3 tools/release.py PASTA   (depois de compilar build/SaveTide.exe e switch/build/savetide.nro)
Publique os três na versão com a etiqueta vX.Y.Z. Os programas instalados leem o update.json da versão mais nova."""
import hashlib, json, os, re, shutil, sys
R = os.path.dirname(os.path.abspath(__file__)) + "/.."; out = sys.argv[1]; os.makedirs(out, exist_ok=True)
v = re.search(r'const Version = "([\d.]+)"', open(R + "/pc/main.go").read())[1]
for p, x in (("/switch/Makefile", rf"VERSION  := {v}\n"), ("/pc/winres/winres.json", f'"{v}"'), ("/switch/src/main.cpp", f'VERSION "{v}"')): assert re.search(x, open(R + p).read()), "versão diferente em " + p
notes = json.load(open(R + "/tools/notes.json")); assert notes["version"] == v, "atualize tools/notes.json"
files = {}
for src in ("build/SaveTide.exe", "switch/build/savetide.nro"):
    b = open(R + "/" + src, "rb").read(); n = os.path.basename(src); assert v.encode() in b and b"127.0.0.1:8899" not in b, "recompile " + n
    files[n] = dict(size=len(b), sha256=hashlib.sha256(b).hexdigest()); shutil.copy(R + "/" + src, out + "/" + n)
json.dump(dict(version=v, notes={k: "\n".join(notes[k]) for k in ("pt", "en")}, files=files), open(out + "/update.json", "w"), ensure_ascii=False, indent=1); print(open(out + "/update.json").read())
