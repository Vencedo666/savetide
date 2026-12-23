"""Google Drive de mentira para os testes: login por código, etiquetas, lixeira, envio em partes e atraso na busca."""
import http.server, json, re, sys, time, urllib.parse as up, email.parser, threading, random
F, TOK, UPL, S = {}, {}, {}, dict(lag=0.0, polls=0, approve=True, revoked=False, expire=False, busy=0, calls=0, conns=0, delay=0.0); n = [0]
CID = "123-abc.apps.googleusercontent.com"
def new(meta, data=None):
    for p in meta.get("parents", ["root"]): assert p == "root" or p in F, "pasta mãe inexistente"
    for k, v in meta.get("appProperties", {}).items(): assert len(k.encode()) + len(v.encode()) <= 124
    n[0] += 1; i = f"id{n[0]:05d}"; F[i] = dict(id=i, name=meta["name"], parents=meta.get("parents", ["root"]), props=meta.get("appProperties", {}), mime=meta.get("mimeType", ""), data=data, trashed=False, t=time.time()); return i
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def out(self, c, j=None, raw=None, h={}):
        b = raw if raw is not None else json.dumps(j or {}).encode(); self.send_response(c); [self.send_header(k, v) for k, v in h.items()]; self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def setup(self): S["conns"] += 1; super().setup()
    def go(self):
        S["calls"] += 1; time.sleep(S["delay"] if not self.path.startswith("/_") else 0); b = self.rfile.read(int(self.headers.get("Content-Length") or 0)); u = up.urlparse(self.path); q = dict(up.parse_qsl(u.query)); p = u.path; m = self.command
        if p.startswith("/api/v2/"): # SteamGridDB de mentira
            if self.headers.get("Authorization") != "Bearer chave-sgdb": return self.out(401, {"success": False, "errors": ["Invalid API key"]})
            S["sg"] = S.get("sg", 0) + 1; G = {1: "Corredores de Neon", 2: "Ilha das Nuvens", 3: "Crônicas do Farol II", 4: "Torneio Meia-Noite", 5: "The Legend of Zelda", 6: "Torneio Meia-Noite 2"}
            if "/search/" in p: t = up.unquote(p.split("/autocomplete/")[1]).split()[0].lower(); t = {"corredores": "corredores", "jardim": "xx"}.get(t, t); return self.out(200, {"success": True, "data": [dict(id=i, name=x, types=[], verified=True) for i, x in G.items() if t in x.lower()]})
            i = int(p.split("/")[-1]); assert q["types"] in ("static", "animated") and q["nsfw"] == "false" and "dimensions" not in q; T = lambda k, w, h: dict(id=i * 100 + k, thumb=f"http://127.0.0.1:{PORT}/thumb/{i}-{k % 10}-{w}x{h}.jpg", width=w, height=h)
            if "/heroes/" in p: return self.out(200, {"success": True, "data": [T(50 + k, 1920, 620) for k in range(2)]}) # banners largos
            if q["types"] == "animated": return self.out(200, {"success": True, "data": [] if i == 2 else [dict(T(70 + k, 600, 900), url=f"http://127.0.0.1:{PORT}/anim/{i}-{k}.webp") for k in range(2)]})
            n = S.get("grids", 4); return self.out(200, {"success": True, "data": [x for k in range(n) for x in ([] if i == 2 else [T(k, 600, 900)]) + [T(10 + k, 920, 430)]] + ([] if i == 2 else [T(30, 512, 512)])}) # jogo 2: nenhuma em pé
        if p.startswith("/anim/"): # capa animada: WebP com quadros
            import io; from PIL import Image, ImageDraw
            fr = []
            for f in range(8): im = Image.new("RGB", (300, 450), (40 + f * 25, 80, 160)); ImageDraw.Draw(im).ellipse([60 + f * 12, 150, 180 + f * 12, 270], fill=(250, 220, 120)); fr.append(im)
            o = io.BytesIO(); fr[0].save(o, "WEBP", save_all=True, append_images=fr[1:], duration=120, loop=0); return self.out(200, raw=o.getvalue())
        if p.startswith("/thumb/"):
            import io; from PIL import Image, ImageDraw
            i, k, d = p[7:-4].split("-"); w, h = [int(x) // 2 for x in d.split("x")]; i, k = int(i), int(k); im = Image.new("RGB", (w, h), ((i * 67 + k * 31) % 200 + 30, (i * 29 + k * 80) % 170 + 30, (i * 110) % 180 + 50)); g = ImageDraw.Draw(im); g.ellipse([w * .2, h * .2, w * .8, h * .2 + w * .6], fill=(250, 220, 160)); g.polygon([(0, h), (w * .5, h * .55), (w, h)], fill=(20, 30, 50)); g.rectangle([3, 3, w - 4, h - 4], outline=(255, 255, 255), width=4)
            o = io.BytesIO(); im.save(o, ("JPEG", "PNG", "WEBP", "JPEG")[k % 4]); return self.out(200, raw=o.getvalue())
        if p.startswith("/releases/"): # versões publicadas no GitHub
            rel = S.get("rel", {}); f = p.split("/")[-1]
            if "/latest/download/" in p and rel: self.send_response(302); self.send_header("Location", f"/releases/download/v{rel['version']}/{f}"); self.send_header("Content-Length", "0"); self.end_headers(); return
            if not rel or f"/v{rel['version']}/" not in p: return self.out(404)
            return self.out(200, raw=open(rel["dir"] + "/" + f, "rb").read())
        if p == "/_set": S.update(json.loads(b)); return self.out(200)
        if p == "/_dump": return self.out(200, {"files": [{k: v for k, v in f.items() if k != "data"} for f in F.values()], "calls": S["calls"], "conns": S["conns"], "sg": S.get("sg", 0)})
        if p in ("/device/code", "/token"):
            f = dict(up.parse_qsl(b.decode()))
            if f.get("client_id") != CID: return self.out(401, {"error": "invalid_client"})
            if p == "/device/code": assert f["scope"].endswith("drive.file"); S["polls"] = 0; return self.out(200, dict(device_code="dev", user_code="ABCD-EFGH", verification_url="https://www.google.com/device", interval=1, expires_in=1800))
            if f.get("client_secret") != "segredo": return self.out(401, {"error": "invalid_client"})
            if f["grant_type"] == "refresh_token":
                if S["revoked"] or not f["refresh_token"].startswith("1//"): return self.out(400, {"error": "invalid_grant"})
            else:
                S["polls"] += 1
                if S["polls"] == 1: return self.out(428, {"error": "authorization_pending"})
                if S["polls"] == 2: return self.out(403, {"error": "slow_down"})
            t = "ya29." + str(random.random()); TOK[t] = time.time(); r = dict(access_token=t, expires_in=3600, scope="https://www.googleapis.com/auth/drive.file", token_type="Bearer")
            if f["grant_type"] != "refresh_token": r["refresh_token"] = "1//" + str(random.random())
            return self.out(200, r)
        if S["expire"]: TOK.clear(); S["expire"] = False
        if self.headers.get("Authorization", "")[7:] not in TOK: return self.out(401, {"error": {"code": 401}})
        if S["busy"]: S["busy"] -= 1; return self.out(403, {"error": {"errors": [{"reason": "userRateLimitExceeded"}]}})
        if p == "/drive/v3/files" and m == "GET":
            if q["q"] == "trashed = false": k = v = None
            else: k, v = re.fullmatch(r"appProperties has \{ key='(\w+)' and value='(\w+)' \} and trashed = false", q["q"]).groups()
            r = sorted((f for f in F.values() if f["props"].get(k) == v and not f["trashed"] and time.time() - f["t"] >= S["lag"]), key=lambda f: f["t"]); s = int(q.get("pageToken", 0)); z = 2 if k else 40; j = {"files": [dict(id=f["id"], name=f["name"], **({"appProperties": f["props"]} if "appProperties" in q["fields"] else {})) for f in r[s:s+z]]}  # páginas pequenas, para exercitar a paginação
            if len(r) > s + z: j["nextPageToken"] = str(s + z)
            return self.out(200, j)
        if p == "/drive/v3/files" and m == "POST": return self.out(200, {"id": new(json.loads(b))})
        if p == "/upload/drive/v3/files" and m == "POST":
            if q["uploadType"] == "multipart":
                assert len(b) < 5 << 20; sep = self.headers["Content-Type"].split("boundary=")[1].encode(); a = b.split(b"--" + sep); assert a[0] == b"" and a[3] == b"--\r\n", a[3]
                part = lambda x: x[2:-2].split(b"\r\n\r\n", 1)[1]; return self.out(200, {"id": new(json.loads(part(a[1])), part(a[2]))})
            k = str(random.random()); UPL[k] = json.loads(b); return self.out(200, h={"Location": f"http://127.0.0.1:{PORT}/upload/drive/v3/files?upload_id={k}"})
        if p == "/upload/drive/v3/files" and m == "PUT": return self.out(200, {"id": new(UPL.pop(q["upload_id"]), b)})
        i = p.split("/")[-1]; f = F.get(i)
        if not f: return self.out(404, {"error": {"code": 404}})
        if p.startswith("/upload/") and m == "PATCH": f["data"] = b; return self.out(200, {"id": i})
        if m == "PATCH": f.update(json.loads(b)); return self.out(200, {"id": i})
        if q.get("alt") == "media": return self.out(200, raw=f["data"])
        return self.out(200, dict(id=i, trashed=f["trashed"]))
    def handle_one(self):
        try: self.go()
        except Exception as e: print("DRIVE FALSO:", repr(e), self.path, file=sys.stderr, flush=True); self.out(400, {"error": "teste: " + repr(e)})
    do_GET = do_POST = do_PUT = do_PATCH = handle_one
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8899
if __name__ == "__main__": http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
