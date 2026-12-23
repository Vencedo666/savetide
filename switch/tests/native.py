"""Saves dos jogos do próprio Switch, como um cloud save: dois consoles, cada um com o seu usuário, e o PC só guardando."""
import subprocess, os, shutil, time, json, sys, urllib.request as u
CLI, PC, D, G = sys.argv[1], sys.argv[2], "/tmp/crossn", "http://127.0.0.1:8899"
HERE = os.path.dirname(os.path.abspath(__file__)); shutil.rmtree(D, ignore_errors=True); os.makedirs(D + "/cfgpc"); os.makedirs(D + "/pc")
json.dump(dict(lang="pt", deviceId="idpc", deviceName="PC", keep=20, lanOn=True, lanPort=8787, lanCode="12345678", ready=True, emulators=[dict(id="ppsspp", name="PPSSPP", kind="psp", path=D + "/pc", enabled=True)]), open(D + "/cfgpc/config.json", "w"))
ZELDA, MARIO = "01007EF00011E000", "0100152000022000"
def console(n, user, nome):  # um Switch de mentira: usuários, nomes dos jogos e os saves
    r = f"{D}/console{n}"; os.makedirs(r + "/nomes"); open(r + "/usuarios.txt", "w").write(f"{user} {nome}\n")
    for t, x in ((ZELDA, "The Legend of Zelda: Breath of the Wild"), (MARIO, "Mario Kart 8 Deluxe")): open(f"{r}/nomes/{t}.txt", "w").write(x)
    return r
A, B = console(1, "AAAA" * 8, "Rodrigo"), console(2, "BBBB" * 8, "Rodrigo2")
def game(c, user, t, files):
    d = f"{c}/{user}/{t}"; shutil.rmtree(d, ignore_errors=True)
    for k, v in files.items(): os.makedirs(os.path.dirname(f"{d}/{k}"), exist_ok=True); open(f"{d}/{k}", "wb").write(v)
def read(c, user, t): d = f"{c}/{user}/{t}"; return {os.path.relpath(os.path.join(p, x), d): open(os.path.join(p, x), "rb").read() for p, _, fs in os.walk(d) for x in fs}
def sw(c, *a, **e):
    env = dict(os.environ, ST_FAKE_DRIVE=G, ST_NATIVE=c, **e); r = subprocess.run([CLI, c + "/cfg", *a], capture_output=True, text=True, timeout=90, env=env); return (r.stdout + r.stderr).strip()
def api(p, **b): url = json.load(open(D + "/cfgpc/runtime.json"))["url"]; base, t = url.split("/?t="); return json.load(u.urlopen(u.Request(base + "/api/" + p, json.dumps(b).encode(), {"X-Token": t})))
def eq(a, b, m): print(("ok   " if a == b else "FALHOU ") + m, "" if a == b else f"{a!r} != {b!r}", flush=True); assert a == b
g = subprocess.Popen([sys.executable, HERE + "/fake_drive.py", "8899"]); p = subprocess.Popen([PC, "--config", D + "/cfgpc", "--background"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); time.sleep(1)
try:
    api("gstart", id="123-abc.apps.googleusercontent.com", secret="segredo"); [api("gpoll") for _ in range(3)]
    for c in (A, B): os.makedirs(c + "/sav", exist_ok=True); assert sw(c, "login", "http://127.0.0.1:8787", "12345678", c + "/sav").startswith("ABCD")
    eq(sw(A, "users"), "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA Rodrigo", "console lista os usuários")
    z1 = {"progress.sav": os.urandom(40000), "slot/1.bin": b"capitulo 3", "slot/2.bin": b""}
    game(A, "A" * 32, ZELDA, z1); game(A, "A" * 32, MARIO, {"save.dat": b"copa 1"}); game(A, "B" * 32, ZELDA, {"outro.sav": b"de outro usuario"})
    sw(A, "native", "AAAA" * 8); l = sw(A, "list")
    eq(l.splitlines(), [f"{MARIO} localOnly 0 Mario Kart 8 Deluxe", f"{ZELDA} localOnly 0 The Legend of Zelda: Breath of the Wild"], "console A vê só os jogos do usuário escolhido, com o nome certo")
    eq(sw(A, "sync"), "enviados 2 baixados 0 conflitos 0", "console A envia os dois saves ao Drive")
    s = {i["key"]: i for i in api("refresh")["items"]}; eq((s[ZELDA]["emu"], s[ZELDA]["title"], s[ZELDA]["hasLocal"], s[ZELDA]["here"]), ("switch", "The Legend of Zelda: Breath of the Wild", False, False), "PC mostra os jogos do Switch, só guardados")
    # console B, outro usuário: o Zelda já foi aberto lá (save novo), o Mario não
    game(B, "B" * 32, ZELDA, {"progress.sav": b"inicio do jogo"}); sw(B, "native", "BBBB" * 8)
    eq(sorted(sw(B, "list").splitlines()), [f"{MARIO} cloudOnly 1 Mario Kart 8 Deluxe", f"{ZELDA} conflict 1 The Legend of Zelda: Breath of the Wild"], "console B: Mario só no cofre, Zelda dos dois lados")
    eq(sw(B, "sync"), "enviados 0 baixados 0 conflitos 1", "sincronizar tudo não cria save de jogo nunca aberto, nem decide o conflito")
    eq("abra o jogo uma vez" in sw(B, "npull", MARIO), True, "baixar o Mario pede para abrir o jogo antes")
    eq(sw(B, "npull", ZELDA), "", "console B escolhe o save do cofre"); eq(read(B, "B" * 32, ZELDA), z1, "save idêntico, com subpasta e arquivo vazio")
    s = {i["key"]: i for i in api("refresh")["items"]}; eq((len(s[ZELDA]["revs"]), s[ZELDA]["revs"][1]["auto"]), (3, True), "o save antigo do console B ficou no histórico")
    # joga no B, volta para o A
    z2 = dict(z1, **{"slot/1.bin": b"capitulo 4"}); game(B, "B" * 32, ZELDA, z2); eq(sw(B, "sync"), "enviados 1 baixados 0 conflitos 0", "console B envia o progresso")
    eq(sw(A, "sync"), "enviados 0 baixados 1 conflitos 0", "console A recebe sozinho"); eq(read(A, "A" * 32, ZELDA), z2, "e continua de onde o B parou")
    eq(read(A, "B" * 32, ZELDA), {"outro.sav": b"de outro usuario"}, "o save do outro usuário do console A não foi tocado")
    # voltar no tempo
    first = [r for r in {i["key"]: i for i in api("refresh")["items"]}[ZELDA]["revs"] if r["device"] == "Switch"][-1]["id"]
    eq(sw(A, "npull", ZELDA, first), "", "console A volta para a primeira versão"); eq(read(A, "A" * 32, ZELDA), z1, "conteúdo da primeira versão")
    eq(sw(A, "npush", MARIO, ST_NATIVE_LIMIT="3"), "ERRO save grande demais para abrir agora. Abra o SaveTide segurando R ao iniciar um jogo, para ter mais memória", "save maior que a memória é recusado com instrução")
    print("TUDO CERTO")
    if os.environ.get("ST_SHOT"): subprocess.run(["bash", os.environ["ST_SHOT"]]) # capturas de tela, com tudo ainda ligado
finally:
    try: api("quit")
    except Exception: pass
    p.wait(8); g.kill()
