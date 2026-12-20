"""Mede o tempo das ações mais comuns com uma internet simulada (150 ms por pedido)."""
import json, os, shutil, subprocess, sys, time, urllib.request as u
CLI, PC, D, HERE = sys.argv[1], sys.argv[2], "/tmp/speed", os.path.dirname(os.path.abspath(__file__)); FAKE = "http://127.0.0.1:8899"; os.environ["ST_FAKE_DRIVE"] = FAKE; os.environ["ASAN_OPTIONS"] = "detect_leaks=0"
shutil.rmtree(D, ignore_errors=True); os.makedirs(D + "/cfgpc"); os.makedirs(D + "/sw"); subprocess.run([sys.executable, HERE + "/../../tools/demo.py", D + "/pc"], check=True)
def fake(**k): u.urlopen(u.Request(FAKE + "/_set", json.dumps(k).encode()))
def dump(): return json.load(u.urlopen(FAKE + "/_dump"))
def api(p, **b): url = json.load(open(D + "/cfgpc/runtime.json"))["url"]; base, t = url.split("/?t="); return json.load(u.urlopen(u.Request(base + "/api/" + p, json.dumps(b).encode(), {"X-Token": t})))
def sw(*a): r = subprocess.run([CLI, D + "/cfgsw", *a], capture_output=True, text=True); return (r.stdout + r.stderr).strip()
def t(n, f): a = dump(); s = time.time(); r = f(); e = time.time() - s; b = dump(); print(f"{n:46}{e:6.2f} s {b['calls'] - a['calls']:4} pedidos {b['conns'] - a['conns'] - 1:4} conexões", flush=True); return r
def start(): p = subprocess.Popen([PC, "--config", D + "/cfgpc", "--background"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); time.sleep(.8); return p
emus = [dict(id="ppsspp", name="PPSSPP", kind="psp", path=D + "/pc", enabled=True)]
json.dump(dict(deviceId="idpc", deviceName="PC", vaultKind="gdrive", keep=20, lanOn=True, lanPort=8787, lanCode="12345678", theme="mare", ready=True, thumb="v", emulators=emus), open(D + "/cfgpc/config.json", "w"))
def play(side, g): open(f"{D}/{side}/{g}DATA00/SAVE.BIN", "wb").write(os.urandom(90000))
g = subprocess.Popen([sys.executable, HERE + "/fake_drive.py", "8899"]); p = start()
try:
    api("gstart", id="123-abc.apps.googleusercontent.com", secret="segredo"); [api("gpoll") for _ in range(3)]; sw("login", "http://127.0.0.1:8787", "12345678", D + "/sw"); fake(delay=.15)
    t("PC: primeiro envio de 5 jogos", lambda: api("sync")); api("quit"); p.wait(8); p = start()
    t("PC: abrir o programa", lambda: api("state")); t("PC: reler o cofre", lambda: api("refresh")); c = api("state")["config"]
    t("PC: trocar o tema", lambda: (api("config", config={**c, "theme": "mata"}), api("state"))); t("PC: trocar o nome", lambda: (api("config", config={**c, "deviceName": "Meu PC"}), api("state")))
    play("pc", "DEMO10001"); t("PC: enviar 1 save", lambda: api("push", emu="ppsspp", key="DEMO10001"))
    t("Switch: abrir", lambda: sw("list")); t("Switch: baixar 5 jogos", lambda: sw("sync")); play("sw", "DEMO10001"); play("sw", "DEMO10002"); t("Switch: enviar 2 saves", lambda: sw("sync")); t("PC: baixar 2 saves", lambda: api("sync"))
    api("sgkey", key="chave-sgdb"); t("PC: buscar capas de 5 jogos", lambda: api("sgauto")); t("Switch: mostrar as capas novas", lambda: sw("list")); t("PC: opções de capa de um jogo", lambda: api("sgimages", game={"id": 1, "name": "x"}))
finally:
    try: api("quit")
    except Exception: pass
    p.wait(8); g.kill()
