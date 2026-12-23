"""Switch (C++) e PC (Go) usando o mesmo Google Drive de mentira, sem falar um com o outro."""
import subprocess, os, shutil, time, json, sys, urllib.request as u
CLI, PC, D, G = sys.argv[1], sys.argv[2], "/tmp/crossg", "http://127.0.0.1:8899"
HERE = os.path.dirname(os.path.abspath(__file__)); shutil.rmtree(D, ignore_errors=True); os.makedirs(D+"/cfgpc"); os.makedirs(D+"/sw")
subprocess.run([sys.executable, HERE+"/../../tools/demo.py", D+"/pc"], check=True)
json.dump(dict(deviceId="idpc", deviceName="PC", keep=20, lanOn=True, lanPort=8787, lanCode="12345678", ready=True, emulators=[dict(id="ppsspp", name="PPSSPP", kind="psp", path=D+"/pc", enabled=True)]), open(D+"/cfgpc/config.json", "w"))
env = dict(os.environ, ST_FAKE_DRIVE=G)
def sw(*a): r = subprocess.run([CLI, D+"/cfgsw", *a], capture_output=True, text=True, timeout=90, env=env); return (r.stdout+r.stderr).strip()
def api(p, **b):
    url = json.load(open(D+"/cfgpc/runtime.json"))["url"]; base, t = url.split("/?t="); return json.load(u.urlopen(u.Request(base+"/api/"+p, json.dumps(b).encode(), {"X-Token": t})))
def fake(**k): u.urlopen(u.Request(G+"/_set", json.dumps(k).encode()))
def dump(): return json.load(u.urlopen(G+"/_dump"))
def pc(): return {i["key"]: i for i in api("refresh")["items"]}
def eq(a, b, m): print(("ok   " if a == b else "FALHOU ")+m, "" if a == b else f"{a!r} != {b!r}", flush=True); assert a == b
def same(): f = lambda r: {os.path.relpath(os.path.join(d, x), r): open(os.path.join(d, x), "rb").read() for d, _, fs in os.walk(r) for x in fs}; return f(D+"/pc") == f(D+"/sw")
def play(side, g, data): open(f"{D}/{side}/{g}DATA00/SAVE.BIN", "wb").write(data)
def start(): p = subprocess.Popen([PC, "--config", D+"/cfgpc", "--background"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); time.sleep(1); return p
g = subprocess.Popen([sys.executable, HERE+"/fake_drive.py", "8899"]); p = start()
try:
    eq("Google" in api("state").get("error", ""), True, "sem login, o PC pede para entrar")
    eq("error" in api("gstart", id="errado", secret="x"), True, "ID errado é recusado na hora")
    eq(api("gstart", id="123-abc.apps.googleusercontent.com", secret="segredo")["code"], "ABCD-EFGH", "PC mostra o código do Google")
    eq([api("gpoll") for _ in range(3)][-1], {"done": True}, "PC entra depois da autorização")
    st = json.dumps(api("state")); eq("segredo" in st or "1//" in st, False, "chave e login não vão para a tela")
    eq(api("sync")["sent"], 5, "PC envia 5 jogos ao Drive")
    eq(sw("login", "http://127.0.0.1:8787", "00000000", D+"/sw").startswith("ERRO código errado"), True, "Switch com código errado não recebe nada")
    eq(sw("login", "http://127.0.0.1:8787", "12345678", D+"/sw"), "ABCD-EFGH 1", "Switch faz o próprio login")
    api("quit"); p.wait(5); print("     (PC desligado a partir daqui)")
    eq(sw("sync"), "enviados 0 baixados 5 conflitos 0", "Switch baixa do Drive com o PC desligado"); eq(same(), True, "arquivos idênticos")
    play("sw", "DEMO10001", b"joguei"); eq(sw("push", "DEMO10001"), "", "Switch envia com o PC desligado")
    p = start(); eq(pc()["DEMO10001"]["state"], "cloudNewer", "PC liga e vê a versão nova"); api("sync"); eq(same(), True, "idênticos de novo")
    play("pc", "DEMO10002", b"pc"); play("sw", "DEMO10002", b"sw"); api("push", emu="ppsspp", key="DEMO10002"); eq("DEMO10002 conflict" in sw("list"), True, "conflito detectado")
    eq(sw("pull", "DEMO10002"), "", "Switch fica com o do PC"); eq(same(), True, "idênticos após conflito")
    big = os.urandom(6 << 20); play("sw", "DEMO10004", big); eq(sw("push", "DEMO10004"), "", "Switch envia save grande (6 MB)"); play("pc", "DEMO10005", big[::-1]); eq(api("push", emu="ppsspp", key="DEMO10005"), {"ok": True}, "PC envia save grande"); api("sync"); sw("sync"); eq(same(), True, "grandes idênticos")
    fake(expire=True); eq(api("refresh").get("error"), None, "PC renova o acesso vencido"); fake(busy=2); eq("DEMO10001" in sw("list"), True, "Switch espera quando o Google está ocupado")
    before = len([f for f in dump()["files"] if f["name"].startswith("idpc")]); fake(lag=8); play("pc", "DEMO10003", b"rapido1"); api("push", emu="ppsspp", key="DEMO10003"); play("pc", "DEMO10003", b"rapido2"); api("push", emu="ppsspp", key="DEMO10003"); api("quit"); p.wait(5); p = start(); api("push", emu="ppsspp", key="DEMO10003"); fake(lag=0)
    fs = dump()["files"]; eq(len([f for f in fs if f["name"] == "idpc.json"]), 1, "busca atrasada não duplica o diário"); eq(len([f for f in fs if f["name"] == "savetide.json"]), 1, "nem o cofre")
    i = {f["id"]: f for f in fs}; z = [f for f in fs if f["name"].endswith(".zip") and "DEMO10001" in i[f["parents"][0]]["name"]]; way = []; f = z[0]
    while f["parents"][0] != "root": f = i[f["parents"][0]]; way.insert(0, f["name"])
    eq(way[:3], ["SaveTide", "saves", "ppsspp"], "pastas organizadas no Drive"); eq(len({x["parents"][0] for x in z}), 1, "uma pasta por jogo")
    r = pc()["DEMO10001"]["revs"]; eq(api("mark", rev=r[-1]["id"], delete=True), {"ok": True}, "apagar versão"); eq(len([f for f in dump()["files"] if f["trashed"]]), 1, "vai para a lixeira do Drive, não some de vez")
    c = dump()["calls"]; sw("list"); print("     chamadas ao Google para abrir o app no Switch:", dump()["calls"]-c)
    # remover um aparelho do cofre
    fake(lag=0); n = {k: len(i["revs"]) for k, i in pc().items()}; d = [x for x in api("state")["devices"] if not x["me"]]; eq(len(d), 1, "PC lista o Switch"); eq(api("rmdevice", id=d[0]["id"]), {"ok": True}, "remove o Switch do cofre")
    s = api("refresh"); eq(len(s["devices"]), 1, "só o PC fica na lista"); eq({i["key"]: len(i["revs"]) for i in s["items"]}, n, "nenhuma versão se perde"); eq("Switch" in {r["device"] for i in s["items"] for r in i["revs"]}, True, "e o nome de quem enviou continua")
    eq("DEMO10001 synced" in sw("list"), True, "Switch volta sozinho se for aberto de novo"); eq(len(api("refresh")["devices"]), 2, "e reaparece na lista"); play("sw", "DEMO10001", b"voltei"); eq(sw("push", "DEMO10001"), "", "e envia normalmente"); api("sync"); sw("sync"); eq(same(), True, "idênticos")
    # abre na hora, sem esperar a internet
    api("quit"); p.wait(8); fake(delay=1.0); p = start(); a = time.time(); s = api("state"); eq((len(s["items"]), s["stale"], time.time() - a < .5), (5, True, True), "lista aparece na hora com a internet lenta"); fake(delay=0); eq(api("refresh")["stale"], False, "e depois confere o cofre")
    # capas
    eq("não aceitou" in api("sgkey", key="errada").get("error", ""), True, "chave errada do SteamGridDB é recusada"); eq(api("sgkey", key="chave-sgdb"), {"ok": True}, "PC conecta o SteamGridDB")
    eq("chave-sgdb" in json.dumps(api("state")), False, "chave não vai para a tela"); r = sw("covers").split("\n"); eq(r[0], "3", "Switch acha 3 capas sozinho, com a chave do cofre")
    c = {k: i["cover"] for k, i in pc().items()}; eq(bool(c["DEMO10001"]["v"] and c["DEMO10001"]["h"]), True, "PC recebe as capas do Switch"); eq(c["DEMO10004"]["game"], 4, "não confunde com a continuação"); eq((c["DEMO10003"].get("none"), c["DEMO10005"].get("none")), (True, True), "sem certeza, fica sem capa"); eq("v" in c["DEMO10002"], False, "só existe deitada")
    b = dump()["sg"]; eq(sw("covers").split("\n")[0], "0", "segunda busca não acha nada novo"); eq(api("sgauto"), {"found": 0}, "nem no PC"); eq(dump()["sg"], b, "e não chama o site de novo")
    ch = api("sgimages", game={"id": 3, "name": "x"}); eq(api("sgpick", emu="ppsspp", key="DEMO10003", game={"id": 3, "name": "Crônicas do Farol II"}, v=ch["v"][2]["thumb"]), {"ok": True}, "PC escolhe capa à mão (webp)"); eq("DEMO10003 1" in sw("covers"), True, "Switch mostra a escolhida")
    eq("error" in api("sgpick", emu="ppsspp", key="DEMO10003", game={"id": 3, "name": "x"}, v="http://127.0.0.1:1/x"), True, "endereço de fora é recusado"); api("sgdrop", emu="ppsspp", key="DEMO10003"); eq("DEMO10003 0" in sw("covers"), True, "voltar à imagem do save vale nos dois")
    # capa escolhida no Switch
    r = sw("choices", "Crônicas do Farol II").split("\n"); eq((r[0], len(r)), ("3 Crônicas do Farol II", 8), "Switch lista as opções (4 em pé, 2 animadas, 1 quadrada)"); eq(sw("pick", "ppsspp/DEMO10003", "3", "Crônicas do Farol II", "v", r[3]), "", "Switch troca a capa")
    api("refresh"); c = pc()["DEMO10003"]["cover"]; eq((c["game"], bool(c["v"] and c["h"])), (3, True), "PC recebe a capa escolhida, nos dois formatos"); eq("DEMO10003 1" in sw("covers"), True, "e o Switch mostra"); eq("imagem" in sw("pick", "ppsspp/DEMO10003", "3", "x", "v", "http://127.0.0.1:1/x"), True, "Switch recusa endereço de fora")
    eq(sw("drop", "ppsspp/DEMO10003"), "", "Switch volta à imagem do save"); api("refresh"); eq(pc()["DEMO10003"]["cover"]["off"], True, "e o PC também")
    # atualização
    import hashlib; R = D + "/rel"; os.makedirs(R); N = R + "/meu.nro"; new = b"\0" * 16 + b"NRO0" + os.urandom(300000); open(R + "/savetide.nro", "wb").write(new); open(N, "wb").write(b"antigo"); U = G + "/releases"
    def rel(v, sha): json.dump(dict(version=v, notes={"pt": "x"}, files={"savetide.nro": dict(size=len(new), sha256=sha)}), open(R + "/update.json", "w")); fake(rel=dict(version=v, dir=R))
    eq("nenhuma versão" in sw("update", U, "0.7.0", N), True, "sem versões publicadas, avisa"); rel("0.7.0", "0"); eq(sw("update", U, "0.7.0", N), "em dia", "mesma versão não atualiza"); rel("0.10.0", "0" * 64); eq("alterada" in sw("update", U, "0.7.0", N) and open(N, "rb").read() == b"antigo", True, "arquivo alterado é recusado")
    rel("0.10.0", hashlib.sha256(new).hexdigest()); eq(sw("update", U, "0.7.0", N), "0.10.0 1", "Switch baixa, confere e troca"); eq((open(N, "rb").read() == new, sorted(os.listdir(R))), (True, ["meu.nro", "savetide.nro", "update.json"]), "sem sobras no cartão")
    for t in ["Chrono Trigger (USA) (Rev 1)", "Snes9x/Legend of Zelda, The - A Link to the Past (USA)", "GOD OF WAR®: GHOST™", "Crash Bandicoot (USA)_1", "Mcd001", "SCUS-94163", "SLUS_012.34", "Pokemon [!]"]: print("     nome:", t, "->", sw("name", t) or "(sem capa)")
    L = ["God of War II", "God of War: Ghost of Sparta", "God of War", "Pokémon Emerald Version", "Final Fantasy VII"]; eq([sw("best", x, *L) for x in ["GOD OF WAR", "God of War 2", "GOD OF WAR GHOST OF SPARTA", "God of War III", "Pokemon - Emerald", "Final Fantasy 7", "Final Fantasy", "Tekken 6"]], ["2", "0", "1", "-1", "3", "4", "-1", "-1"], "Switch escolhe os mesmos jogos que o PC")
    fake(revoked=True, expire=True); eq("novo login" in sw("list"), True, "acesso revogado: Switch avisa"); eq("novo login" in api("refresh").get("offline", ""), True, "PC avisa, sem esconder a lista"); eq(len(api("state")["items"]), 5, "lista continua na tela")
finally:
    try: api("quit")
    except Exception: pass
    p.wait(8); g.kill()
print("TUDO CERTO")
