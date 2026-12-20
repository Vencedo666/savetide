"""Gera os ícones do SaveTide (Switch 256x256 .jpg e Windows .png). Desenho próprio."""
import cairocffi as c, math, sys, os
from PIL import Image
root=os.path.join(os.path.dirname(os.path.abspath(__file__)),"..")
def draw(n,rounded):
    s=c.ImageSurface(c.FORMAT_ARGB32,n,n); g=c.Context(s); g.scale(n/256,n/256)
    if rounded:
        for x,y,a in((198,58,-90),(198,198,0),(58,198,90),(58,58,180)): g.arc(x,y,54,math.radians(a),math.radians(a+90))
        g.close_path(); g.clip()
    p=c.LinearGradient(0,0,256,256); p.add_color_stop_rgb(0,.12,.36,.40); p.add_color_stop_rgb(1,.04,.14,.18); g.set_source(p); g.paint()
    p=c.RadialGradient(210,230,10,210,230,170); p.add_color_stop_rgba(0,.95,.62,.45,.45); p.add_color_stop_rgba(1,.95,.62,.45,0); g.set_source(p); g.paint()
    g.arc(128,128,82,0,7); g.clip()
    p=c.LinearGradient(46,46,200,160); p.add_color_stop_rgb(0,.56,.88,.80); p.add_color_stop_rgb(1,.29,.65,.66); g.set_source(p); g.paint()
    g.set_source_rgba(.05,.17,.21,1); g.move_to(40,136); g.curve_to(75,100,95,108,128,130); g.curve_to(160,152,185,150,216,118); g.line_to(216,216); g.line_to(40,216); g.fill()
    p=c.LinearGradient(46,120,210,210); p.add_color_stop_rgb(0,1,.77,.58); p.add_color_stop_rgb(1,.96,.55,.45); g.set_source(p)
    g.move_to(40,152); g.curve_to(75,116,95,124,128,146); g.curve_to(160,168,185,166,216,134); g.line_to(216,216); g.line_to(40,216); g.fill()
    return Image.frombytes("RGBA",(n,n),bytes(s.get_data()),"raw","BGRa")
draw(256,False).convert("RGB").save(root+"/switch/icon.jpg",quality=94)
os.makedirs(root+"/pc/winres",exist_ok=True); draw(256,True).save(root+"/pc/winres/icon.png")
