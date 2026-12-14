# Створює значки доку romfs/icons/*.png (запуск: python tools/dock_icons.py <тека>, далі зменшити до 48×48)
# Значки доку onyxshell: лінія із заокругленими кінцями, малюються з запасом ×8 і зменшуються (згладжування)
from PIL import Image, ImageDraw
import math, sys
OUT=sys.argv[1]; S=96; K=8; N=S*K
W=9.5*K   # товщина лінії в пікселях 96-px значка
def canvas(): return Image.new('L',(N,N),0)
def P(x,y): return (x*K*S/24, y*K*S/24)       # координати в сітці 24×24
def line(d,pts,w=W):
    pts=[P(*p) for p in pts]
    d.line(pts,fill=255,width=int(w),joint='curve')
    for p in (pts[0],pts[-1]): d.ellipse([p[0]-w/2,p[1]-w/2,p[0]+w/2,p[1]+w/2],fill=255)
def rrect(d,x0,y0,x1,y1,r,w=W):
    d.rounded_rectangle([*P(x0,y0),*P(x1,y1)],radius=r*K*S/24,outline=255,width=int(w))
def arc(d,cx,cy,r,a0,a1,w=W,steps=64):
    pts=[(cx+r*math.cos(math.radians(a0+(a1-a0)*i/steps)),cy+r*math.sin(math.radians(a0+(a1-a0)*i/steps))) for i in range(steps+1)]
    line(d,pts,w)
def circle(d,cx,cy,r,fill=False,w=W):
    a,b=P(cx-r,cy-r),P(cx+r,cy+r)
    if fill: d.ellipse([*a,*b],fill=255)
    else: d.ellipse([*a,*b],outline=255,width=int(w))
def save(img,name):
    img=img.resize((S,S),Image.LANCZOS)
    out=Image.new('RGBA',(S,S),(255,255,255,0)); out.putalpha(img); out.save(f'{OUT}/{name}.png')

# Альбом: рамка й «гори»
im=canvas(); d=ImageDraw.Draw(im)
rrect(d,3,4,21,20,3)
line(d,[(6.5,16.5),(10,11.5),(13,15),(15,12.5),(17.5,16.5)])
circle(d,16,8.5,1.5,fill=True); save(im,'album')
# Пошук: лупа
im=canvas(); d=ImageDraw.Draw(im)
circle(d,10.5,10.5,6); line(d,[(15,15),(20,20)]); save(im,'search')
# Контролери: нахилений Joy-Con з кнопками
im=canvas(); d=ImageDraw.Draw(im)
c,s=math.cos(math.radians(-40)),math.sin(math.radians(-40))
def R(x,y): x-=12;y-=12; return (12+x*c-y*s,12+x*s+y*c)
# капсула 20×9
pts=[]
for a in range(90,271,6): pts.append(R(7.5+4.5*math.cos(math.radians(a)),12+4.5*math.sin(math.radians(a))))
for a in range(-90,91,6): pts.append(R(16.5+4.5*math.cos(math.radians(a)),12+4.5*math.sin(math.radians(a))))
pts.append(pts[0]); line(d,pts)
for (x,y) in [(15.5,10.6),(15.5,13.4),(17.2,12)]:
    cx,cy=R(x,y); circle(d,cx,cy,.95,fill=True)
a,b=R(6,12),R(9,12); line(d,[a,b],W*.85); a,b=R(7.5,10.5),R(7.5,13.5); line(d,[a,b],W*.85)
save(im,'controller')
# Налаштування: велике порожнє кільце й вісім коротких променів, прикріплених до нього, з рівними кінцями (як шестірня Switch 2)
im=canvas(); d=ImageDraw.Draw(im)
circle(d,12,12,7.0,w=W*.85)
for i in range(8):
    a=math.radians(i*45-90)
    d.line([P(12+7.0*math.cos(a),12+7.0*math.sin(a)),P(12+10.2*math.cos(a),12+10.2*math.sin(a))],fill=255,width=int(W*.85))
save(im,'settings')
# Живлення
im=canvas(); d=ImageDraw.Draw(im)
arc(d,12,12.8,7.6,-55,235); line(d,[(12,3.6),(12,11)]); save(im,'power')
# Homebrew: >_
im=canvas(); d=ImageDraw.Draw(im)
line(d,[(5,7.5),(10,12),(5,16.5)]); line(d,[(13,17),(19,17)]); save(im,'homebrew')
