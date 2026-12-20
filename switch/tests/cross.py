"""Teste cruzado: núcleo do Switch (C++) <-> programa do PC (Go), pela rede local."""
import subprocess, os, shutil, time, json, sys, filecmp
CLI, PC, D = sys.argv[1], sys.argv[2], "/tmp/cross"
shutil.rmtree(D, ignore_errors=True); os.makedirs(D+"/cfgpc"); os.makedirs(D+"/sw")
subprocess.run([sys.executable, os.path.join(os.path.dirname(__file__), "../../tools/demo.py"), D+"/pc"], check=True)
json.dump(dict(deviceId="idpc", deviceName="PC", vaultKind="folder", vaultPath=D+"/cofre", keep=20, lanOn=True, lanPort=8787, lanCode="12345678", theme="mare", ready=True,
  emulators=[dict(id="ppsspp", name="PPSSPP", kind="psp", path=D+"/pc", enabled=True)]), open(D+"/cfgpc/config.json", "w"))
def sw(*a): r = subprocess.run([CLI, D+"/cfgsw", *a], capture_output=True, text=True, timeout=60); return (r.stdout+r.stderr).strip()
def api(p, **b):
    import urllib.request as u
    url = json.load(open(D+"/cfgpc/runtime.json"))["url"]; base, t = url.split("/?t=")
    return json.load(u.urlopen(u.Request(base+"/api/"+p, json.dumps(b).encode(), {"X-Token": t})))
def pc(): return {i["key"]: i for i in api("refresh")["items"]}
def eq(a, b, m): print(("ok   " if a == b else "FALHOU ")+m, "" if a == b else f"{a!r} != {b!r}"); assert a == b
def same(): 
    f = lambda r: {os.path.relpath(os.path.join(d, x), r): open(os.path.join(d, x), "rb").read() for d, _, fs in os.walk(r) for x in fs}
    return f(D+"/pc") == f(D+"/sw")
def play(side, g, data): open(f"{D}/{side}/{g}DATA00/SAVE.BIN", "wb").write(data)
p = subprocess.Popen([PC, "--config", D+"/cfgpc", "--background"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); time.sleep(1)
try:
    eq(sw("find").split(" ")[0], "PC", "Switch acha o PC na rede")
    sw("conf", "http://127.0.0.1:8787", "00000000", D+"/sw"); eq("código errado" in sw("list"), True, "código errado é recusado")
    sw("conf", "http://127.0.0.1:8787", "12345678", D+"/sw")
    eq(api("sync")["sent"], 5, "PC envia 5 jogos"); eq(sw("sync"), "enviados 0 baixados 5 conflitos 0", "Switch baixa os 5"); eq(same(), True, "arquivos idênticos, byte a byte")
    eq("Crônicas do Farol" in sw("list"), True, "nomes com acento")
    play("sw", "DEMO10001", b"joguei no switch"); eq("DEMO10001 localNewer" in sw("list"), True, "Switch percebe que jogou")
    eq(sw("push", "DEMO10001"), "", "Switch envia"); eq(pc()["DEMO10001"]["state"], "cloudNewer", "PC vê versão nova"); eq(api("pulse")["by"], "Switch", "PC é avisado")
    eq(api("pull", emu="ppsspp", key="DEMO10001"), {"ok": True}, "PC baixa o zip feito pelo Switch"); eq(same(), True, "idênticos de novo")
    play("pc", "DEMO10002", b"pc"); play("sw", "DEMO10002", b"sw"); api("push", emu="ppsspp", key="DEMO10002"); eq("DEMO10002 conflict" in sw("list"), True, "conflito detectado")
    eq(sw("sync"), "enviados 0 baixados 0 conflitos 1", "sincronizar tudo não mexe no conflito"); eq(sw("pull", "DEMO10002"), "", "Switch fica com o do PC"); eq(same(), True, "idênticos após conflito")
    r = pc()["DEMO10002"]["revs"]; eq(len(r) >= 3 and any(x.get("auto") for x in r), True, "save trocado foi para o histórico")
    old = None; mine = False
    for l in sw("revs").split("\n"):
        if not l.startswith("  "): mine = l.startswith("DEMO10001")
        elif mine: old = l.split()[0]
    eq(sw("pull", "DEMO10001", old), "", "Switch restaura a versão mais antiga"); eq(pc()["DEMO10001"]["state"], "cloudNewer", "PC recebe o aviso da restauração"); api("sync"); eq(same(), True, "PC acompanha a restauração")
    v = [x for x in os.listdir(D+"/cofre/saves/ppsspp") if "DEMO10001" in x]; eq(len(v), 1, "uma pasta só por jogo")
    b = [f for f in os.listdir(f"{D}/cofre/saves/ppsspp/{v[0]}") if f.endswith(".zip")]; eq(len(b), 2, "todas as versões nessa pasta")
    play("sw", "DEMO10003", b"novo"); sw("push", "DEMO10003"); z = [f for d, _, fs in os.walk(D+"/cofre/saves") for f in [os.path.join(d, x) for x in fs] if "DEMO10003" in d and "_Switch_" in f][0]
    open(z, "r+b").write(b"lixo"); r = api("pull", emu="ppsspp", key="DEMO10003"); eq("error" in r, True, "zip danificado é recusado"); eq(open(D+"/pc/DEMO10003DATA00/SAVE.BIN", "rb").read() != b"novo", True, "save do PC intacto")
    os.makedirs(D+"/q"); eq(sw("crash", D+"/q"), "ok", "queda de energia em 7 pontos da troca")
finally:
    try: api("quit")
    except Exception: pass
    p.wait(5)
print("TUDO CERTO"); 
