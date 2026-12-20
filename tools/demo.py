"""Cria saves de PSP falsos para testar (nenhum conteúdo de jogo real)."""
import struct, sys, os, io, time
from PIL import Image, ImageDraw
def sfo(title, sub):
    ks=[("CATEGORY",b"MS\0"),("SAVEDATA_TITLE",sub.encode()+b"\0"),("TITLE",title.encode()+b"\0")]
    kt=b"".join(k.encode()+b"\0" for k,_ in ks); kt+=b"\0"*(-len(kt)%4); dt=b""; idx=b""; ko=0
    for k,v in ks:
        idx+=struct.pack("<HHIII",ko,0x0204,len(v),len(v),len(dt)); dt+=v+b"\0"*(-len(v)%4); ko+=len(k)+1
    b=20+len(idx); return b"\0PSF"+struct.pack("<IIII",0x101,b,b+len(kt),len(ks))+idx+kt+dt
def icon(c1,c2,n):
    im=Image.new("RGB",(144,80)); d=ImageDraw.Draw(im)
    for x in range(144): d.line([(x,0),(x,80)],fill=tuple(int(a+(b-a)*x/143) for a,b in zip(c1,c2)))
    for i in range(n): d.ellipse([20+i*26,24-i*3,52+i*26,56+i*3],outline=(255,255,255),width=3)
    o=io.BytesIO(); im.save(o,"PNG"); return o.getvalue()
G=[("DEMO10001","Corredores de Néon",(230,90,60),(60,30,90),3,0.02),("DEMO10002","Ilha das Nuvens",(90,180,220),(240,220,170),2,1.2),("DEMO10003","Crônicas do Farol",(30,60,90),(220,170,80),4,30),("DEMO10004","Torneio Meia-Noite",(40,20,50),(200,60,110),1,80),("DEMO10005","Jardim de Circuitos",(40,120,80),(190,220,120),3,200)]
root=sys.argv[1]; pick=sys.argv[2].split(",") if len(sys.argv)>2 else None
for gid,t,a,b,n,h in G:
    if pick and gid not in pick: continue
    d=os.path.join(root,gid+"DATA00"); os.makedirs(d,exist_ok=True)
    for f,c in (("PARAM.SFO",sfo(t,"Capítulo 3")),("ICON0.PNG",icon(a,b,n)),("SAVE.BIN",os.urandom(180000))):
        p=os.path.join(d,f); open(p,"wb").write(c); ts=time.time()-h*3600; os.utime(p,(ts,ts))
