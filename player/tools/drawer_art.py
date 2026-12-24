#!/usr/bin/env python3
"""Pixel art of the drawer: icons and stamps, as text rows for studio.twl/sprites.c.
Usage: drawer_art.py [folder for preview PNGs]. Needs Pillow."""
import math, os, sys
from PIL import Image, ImageDraw
pal={'K':(30,30,40),'W':(255,255,255),'R':(220,52,60),'O':(248,140,48),'Y':(252,214,70),'G':(76,170,90),'B':(50,110,210),'S':(150,214,246),'P':(255,184,206),'V':(130,86,180),'N':(132,84,48),'T':(236,204,150),'A':(196,200,208),'D':(110,116,130),'L':(120,200,150)}
K,W,R,O,Y,G,B,S,P,V,N,T,A,D,L=[pal[c] for c in 'KWROYGBSPVNTADL']
icons={}
def ic(name,w,h):
    def deco(f):
        im=Image.new('RGB',(w,h),(255,0,255)); d=ImageDraw.Draw(im); d.fontmode='1'; f(d); icons[name]=im; return f
    return deco
@ic('MEMO',19,20)
def _(d):
    d.rectangle((1,1,17,19),fill=W,outline=K); d.rectangle((2,2,16,4),fill=R)
    for x in (4,9,14): d.line((x,0,x,3),fill=K)
    for i in range(4): d.line((4,8+i*3,14-(i==3)*5,8+i*3),fill=B)
@ic('STICKY',22,20)
def _(d):
    d.rectangle((7,0,21,14),fill=P,outline=K); d.rectangle((0,4,15,19),fill=Y,outline=K); d.line((3,9,12,9),fill=K); d.line((3,12,10,12),fill=K); d.polygon([(11,19),(15,15),(15,19)],fill=O,outline=K)
@ic('PAINT',24,19)
def _(d):
    d.ellipse((0,1,22,18),fill=T,outline=K); d.ellipse((13,11,18,15),fill=W,outline=K)
    for x,y,c in ((4,9,R),(7,4,Y),(13,3,G),(17,7,B),(6,13,V)): d.rectangle((x,y,x+2,y+2),fill=c)
@ic('DIARY',19,20)
def _(d):
    d.rectangle((1,0,18,19),fill=L,outline=K); d.line((4,1,4,18),fill=G); d.rectangle((7,3,16,9),fill=W); d.polygon([(7,9),(10,6),(13,9)],fill=B); d.point((14,4),fill=O); d.point((15,4),fill=O); d.point((14,5),fill=O); d.point((15,5),fill=O)
    d.line((7,12,16,12),fill=W); d.line((7,15,13,15),fill=W)
@ic('FLIP',22,20)
def _(d):
    for i in range(3): d.rectangle((6-i*3,i*3,21-i*3,11+i*4),fill=W,outline=K)
    d.polygon([(4,10),(4,16),(10,13)],fill=R)
@ic('TAPE',25,17)
def _(d):
    d.rectangle((1,0,23,16),fill=D,outline=K); d.point((0,0)); d.rectangle((3,2,21,10),fill=T); d.rectangle((3,2,21,4),fill=O); d.rectangle((6,5,18,10),fill=K)
    for x in (7,13): d.ellipse((x,5,x+4,9),fill=W,outline=A)
    d.line((8,14,16,14),fill=K); d.line((7,15,17,15),fill=K)
@ic('SYNC',24,19)
def _(d):
    d.rectangle((6,1,22,3),fill=D); d.rectangle((6,8,19,10),fill=R); d.rectangle((6,15,16,17),fill=D); d.polygon([(0,6),(0,12),(4,9)],fill=R)
@ic('VOICE',17,20)
def _(d):
    d.rounded_rectangle((5,0,11,11),3,fill=R,outline=K); d.line((7,3,9,3),fill=P); d.line((7,5,9,5),fill=P); d.arc((2,4,14,15),0,180,fill=K); d.line((8,15,8,18),fill=K); d.line((4,19,12,19),fill=K)
@ic('PHOTO',17,20)
def _(d):
    d.rectangle((2,0,14,19),fill=W,outline=K)
    for i,c in enumerate((P,S,Y)): d.rectangle((4,2+i*6,12,6+i*6),fill=c); d.rectangle((7,4+i*6,9,6+i*6),fill=N)
@ic('TRASH',13,14)
def _(d):
    d.rectangle((0,2,12,3),fill=K); d.rectangle((4,0,8,1),fill=K); d.rectangle((1,4,11,13),fill=A,outline=K)
    for x in (4,6,8): d.line((x,6,x,11),fill=K)
# tools, 14 x 14
@ic('T_PENCIL',14,14)
def _(d):
    d.line((3,11,11,3),fill=Y,width=3); d.polygon([(0,13),(1,9),(4,12)],fill=T); d.point((0,13),fill=K); d.point((1,12),fill=K); d.line((10,1,12,3),fill=P,width=2)
@ic('T_PEN',14,14)
def _(d):
    d.line((3,11,11,3),fill=B,width=3); d.polygon([(0,13),(1,9),(4,12)],fill=A); d.point((0,13),fill=K); d.line((9,2,12,5),fill=K)
@ic('T_BRUSH',14,14)
def _(d):
    d.line((6,7,12,1),fill=N,width=2); d.line((5,6,8,9),fill=A,width=2); d.polygon([(0,13),(2,8),(5,8),(6,11),(3,13)],fill=R)
@ic('T_MARKER',14,14)
def _(d):
    d.line((5,9,11,3),fill=V,width=5); d.polygon([(1,12),(3,8),(6,11)],fill=K); d.line((0,13,3,13),fill=V)
@ic('T_LIGHT',14,14)
def _(d):
    d.line((6,8,11,3),fill=Y,width=5); d.polygon([(2,11),(4,7),(7,10)],fill=G); d.rectangle((0,12,9,13),fill=Y)
@ic('T_CRAYON',14,14)
def _(d):
    d.line((3,10,10,3),fill=R,width=4); d.line((5,10,9,6),fill=K); d.line((3,8,7,4),fill=K); d.polygon([(0,13),(1,9),(4,12)],fill=O)
@ic('T_CHALK',14,14)
def _(d):
    d.line((3,10,10,3),fill=W,width=4); d.line((1,9,8,2),fill=A); d.line((5,12,12,5),fill=D); d.point([(0,13),(2,13),(4,13),(1,12),(6,13)],fill=D)
@ic('T_SPRAY',14,14)
def _(d):
    d.rectangle((6,5,12,13),fill=S,outline=K); d.rectangle((8,2,10,4),fill=D); d.point([(5,2),(3,1),(3,3),(1,0),(1,2),(1,4),(0,1),(0,3)],fill=R)
@ic('T_GEL',14,14)
def _(d):
    d.line((3,11,11,3),fill=P,width=3); d.polygon([(0,13),(1,9),(4,12)],fill=W); d.point([(6,8),(8,5),(10,4)],fill=W); d.line((11,9,11,13),fill=V); d.line((9,11,13,11),fill=V)
@ic('T_RAINBOW',14,14)
def _(d):
    for i,c in enumerate((R,O,Y,G,B)): d.arc((i,2+i,13-i,20-i),180,360,fill=c)
@ic('T_ERASER',14,14)
def _(d):
    d.polygon([(0,9),(6,3),(12,9),(8,13),(4,13)],fill=P,outline=K); d.line((3,6,9,12),fill=K); d.polygon([(7,4),(11,8),(8,11),(4,7)],fill=W)
@ic('T_FILL',14,14)
def _(d):
    d.polygon([(0,7),(6,1),(11,6),(5,12)],fill=W,outline=K); d.line((2,7,9,7),fill=B); d.polygon([(3,8),(8,8),(5,11)],fill=B); d.arc((3,0,8,6),180,320,fill=K); d.line((12,8,12,12),fill=B); d.line((13,9,13,11),fill=B); d.line((11,9,11,11),fill=B)
@ic('T_SHAPE',14,14)
def _(d):
    d.ellipse((0,0,8,8),fill=S,outline=K); d.rectangle((5,5,13,13),fill=Y,outline=K)
@ic('T_SELECT',14,14)
def _(d):
    for i in range(0,14,4): d.line((i,0,i+1,0),fill=K); d.line((i,13,i+1,13),fill=K); d.line((0,i,0,i+1),fill=K); d.line((13,i,13,i+1),fill=K)
    d.line((7,4,7,10),fill=K); d.line((4,7,10,7),fill=K)
@ic('T_TEXT',14,14)
def _(d):
    d.line((1,1,12,1),fill=K,width=2); d.rectangle((6,2,7,12),fill=K); d.line((1,2,1,4),fill=K); d.line((12,2,12,4),fill=K); d.line((4,12,9,12),fill=K)
@ic('T_STAMP',14,14)
def _(d):
    d.polygon([(6,0),(8,4),(13,5),(9,8),(10,13),(6,10),(3,13),(4,8),(0,5),(5,4)],fill=Y,outline=K)
@ic('T_PICK',14,14)
def _(d):
    d.line((2,11,8,5),fill=S,width=3); d.line((7,3,11,7),fill=K,width=2); d.rectangle((9,1,12,4),fill=K); d.point((0,13),fill=R); d.point((1,12),fill=R); d.point((1,13),fill=R); d.point((0,12),fill=R)
@ic('T_HAND',14,14)
def _(d):
    d.rounded_rectangle((3,6,11,13),2,fill=T,outline=K)
    for x in (3,5,7,9): d.rectangle((x,1+(x in(3,9)),x+2,8),fill=T,outline=K)
    d.rectangle((4,6,10,11),fill=T); d.line((0,7,3,10),fill=K)
@ic('T_UNDO',14,14)
def _(d):
    d.arc((3,3,13,13),200,60,fill=K,width=2); d.polygon([(0,6),(6,6),(3,11)],fill=K)
@ic('T_REDO',14,14)
def _(d):
    d.arc((0,3,10,13),120,340,fill=K,width=2); d.polygon([(7,6),(13,6),(10,11)],fill=K)
@ic('T_LAYERS',14,14)
def _(d):
    for i,c in enumerate((A,S,W)): d.polygon([(0,9-i*3),(6,6-i*3),(13,9-i*3),(7,12-i*3)],fill=c,outline=K)
@ic('T_ZOOM',14,14)
def _(d):
    d.ellipse((0,0,9,9),fill=W,outline=K); d.line((9,9,13,13),fill=K,width=2); d.line((3,4,6,4),fill=K); d.line((3,5,6,5),fill=K); d.line((4,3,4,6),fill=K); d.line((5,3,5,6),fill=K)
@ic('NOTE',9,12)
def _(d):
    d.line((3,1,3,9),fill=K); d.line((8,0,8,8),fill=K); d.line((3,1,8,0),fill=K); d.line((3,2,8,1),fill=K); d.ellipse((0,8,3,11),fill=K); d.ellipse((5,7,8,10),fill=K)
@ic('PENCIL',13,11)
def _(d):
    d.line((3,8,10,1),fill=O,width=3); d.polygon([(0,10),(1,6),(4,9)],fill=T); d.point([(0,10),(1,10),(0,9)],fill=K); d.line((9,0,11,2),fill=P); d.line((10,0,12,2),fill=P)
@ic('PIN',9,13)
def _(d):
    d.ellipse((0,0,8,8),fill=R,outline=K); d.point([(2,2),(3,2),(2,3)],fill=W); d.line((4,9,4,12),fill=D)
@ic('CAL',17,17)
def _(d):
    d.rectangle((0,2,16,16),fill=W,outline=K); d.rectangle((1,3,15,6),fill=R); d.line((4,0,4,4),fill=K); d.line((12,0,12,4),fill=K)
    for y in (9,12):
        for x in (3,7,11): d.rectangle((x,y,x+1,y+1),fill=D)
@ic('SUN',13,13)
def _(d):
    d.ellipse((3,3,9,9),fill=O);
    for p in ((6,0,6,1),(6,11,6,12),(0,6,1,6),(11,6,12,6),(2,2,2,2),(10,2,10,2),(2,10,2,10),(10,10,10,10)): d.line(p,fill=O)
@ic('CLOUD',15,11)
def _(d):
    d.ellipse((0,4,7,10),fill=A); d.ellipse((3,0,11,9),fill=A); d.ellipse((8,4,14,10),fill=A); d.rectangle((3,6,11,10),fill=A); d.line((3,10,12,10),fill=D)
@ic('RAIN',13,13)
def _(d):
    d.pieslice((0,0,12,12),180,360,fill=B); d.line((6,6,6,11),fill=K); d.line((4,11,6,12),fill=K); d.point((6,0),fill=K)
@ic('SNOW',13,13)
def _(d):
    d.line((6,0,6,12),fill=S); d.line((1,3,11,9),fill=S); d.line((1,9,11,3),fill=S); d.point([(6,6),(4,1),(8,1),(4,11),(8,11)],fill=B)
@ic('WIND',13,11)
def _(d):
    d.line((0,3,8,3),fill=D); d.arc((6,0,10,3),180,90,fill=D); d.line((0,6,11,6),fill=D); d.line((0,9,6,9),fill=D); d.point((12,5),fill=D)
# Stamps have a white rim, like cut-out stickers.
ST={}
def st(name,w,h):
    def deco(f):
        im=Image.new('RGB',(w,h),(255,0,255)); d=ImageDraw.Draw(im); d.fontmode='1'; f(d); ST[name]=im; return f
    return deco
def star(cx,cy,r,q,n=5,rot=-90):
    return [(cx+(r if i%2==0 else q)*math.cos(math.radians(rot+i*180/n)),cy+(r if i%2==0 else q)*math.sin(math.radians(rot+i*180/n))) for i in range(n*2)]
@ic('S_LINE',14,14)
def _(d):
    d.line((1,12,12,1),fill=K,width=2)
@ic('S_RECT',14,14)
def _(d):
    d.rectangle((0,2,13,11),outline=K,width=2)
@ic('S_OVAL',14,14)
def _(d):
    d.ellipse((0,1,13,12),outline=K,width=2)
@ic('S_RECTF',14,14)
def _(d):
    d.rectangle((0,2,13,11),fill=K)
@ic('S_OVALF',14,14)
def _(d):
    d.ellipse((0,1,13,12),fill=K)
@ic('MENU',11,9)
def _(d):
    for y in (0,4,8): d.line((0,y,10,y),fill=K)
@st('STAR',24,23)
def _(d):
    d.polygon(star(11.5,12.5,11.5,5.2),fill=Y,outline=K); d.line((9,8,11,5),fill=W); d.line((8,9,8,10),fill=W); d.point([(9,12),(14,12)],fill=K); d.point([(9,13),(14,13)],fill=K); d.line((11,15,12,15),fill=K); d.point([(7,14),(16,14)],fill=O)
@st('HEART',23,20)
def _(d):
    rows=["....KKKKK.....KKKKK....","..KKRRRRRKK.KKRRRRRKK..",".KRRRRRRRRRKRRRRRRRRRK.",".KRRWWRRRRRRRRRRRRRRRK.","KRRWWRRRRRRRRRRRRRRRRRK","KRRWRRRRRRRRRRRRRRRRRRK","KRRWRRRRRRRRRRRRRRRRRRK","KRRRRRRRRRRRRRRRRRRRRRK","KRRRRRRRRRRRRRRRRRRRRRK",".KRRRRRRRRRRRRRRRRRRRK.",".KRRRRRRRRRRRRRRRRRRRK.","..KRRRRRRRRRRRRRRRRRK..","...KRRRRRRRRRRRRRRRK...","....KRRRRRRRRRRRRRK....",".....KRRRRRRRRRRRK.....","......KRRRRRRRRRK......",".......KRRRRRRRK.......","........KRRRRRK........",".........KRRRK.........","..........KKK.........."]
    for j,r in enumerate(rows):
        for i,c in enumerate(r):
            if c!='.': d.point((i,j),fill=pal[c])
@st('NOTE2',22,23)
def _(d):
    d.polygon([(7,2),(20,0),(20,4),(7,6)],fill=B,outline=K); d.line((7,2,7,18),fill=K,width=1); d.line((8,3,8,18),fill=B); d.line((20,0,20,16),fill=K); d.line((19,2,19,16),fill=B); d.ellipse((1,15,9,22),fill=B,outline=K); d.ellipse((13,13,21,20),fill=B,outline=K); d.point([(3,17),(4,17),(15,15),(16,15)],fill=S)
@st('FLOWER',24,24)
def _(d):
    for a in range(5):
        x=11.5+7*math.cos(math.radians(-90+72*a)); y=11.5+7*math.sin(math.radians(-90+72*a)); d.ellipse((x-4.6,y-4.6,x+4.6,y+4.6),fill=P,outline=K)
    d.ellipse((5,5,18,18),fill=P); d.ellipse((8,8,15,15),fill=Y,outline=O)
@st('CLOVER',22,25)
def _(d):
    d.line((11,13,14,24),fill=G,width=2)
    for x,y in ((6,6),(15,6),(6,14),(15,14)): d.ellipse((x-5,y-5,x+5,y+5),fill=L,outline=K)
    d.rectangle((6,6,15,14),fill=L); d.line((10,3,10,17),fill=G); d.line((3,10,18,10),fill=G)
@st('SUN2',27,27)
def _(d):
    d.polygon(star(13,13,13,8,12),fill=O); d.ellipse((5,5,21,21),fill=Y,outline=K); d.point([(10,11),(10,12),(16,11),(16,12)],fill=K); d.arc((10,11,16,17),20,160,fill=K); d.line((7,14,8,14),fill=O); d.line((18,14,19,14),fill=O)
@st('MOON',22,24)
def _(d):
    d.ellipse((0,1,21,22),fill=Y,outline=K); d.ellipse((7,-2,25,16),fill=(255,0,255),outline=K); d.rectangle((20,0,22,16),fill=(255,0,255)); d.line((3,11,3,14),fill=W); d.point([(8,16),(12,18)],fill=K); d.polygon(star(16,6,4,1.7),fill=W,outline=K)
@st('CLOUD2',28,19)
def _(d):
    for e in ((0,7,13,18),(5,1,18,16),(13,5,27,18)): d.ellipse(e,fill=W,outline=K)
    d.rectangle((6,6,20,16),fill=W); d.line((6,18,21,18),fill=K); d.rectangle((5,16,22,17),fill=W); d.point([(10,10),(10,11),(17,10),(17,11)],fill=K); d.line((12,13,15,13),fill=K); d.point([(8,13),(19,13)],fill=P); d.line((3,16,8,17),fill=S)
@st('BOLT',17,24)
def _(d):
    d.polygon([(9,0),(1,13),(7,13),(4,23),(16,9),(10,9),(14,0)],fill=Y,outline=K); d.line((9,3,5,10),fill=W)
@st('RIBBON',28,20)
def _(d):
    d.polygon([(13,9),(2,1),(0,6),(1,14),(3,15)],fill=R,outline=K); d.polygon([(14,9),(25,1),(27,6),(26,14),(24,15)],fill=R,outline=K); d.polygon([(12,10),(6,19),(11,17)],fill=R,outline=K); d.polygon([(15,10),(21,19),(16,17)],fill=R,outline=K); d.ellipse((10,5,17,13),fill=O,outline=K); d.line((4,6,8,8),fill=P); d.line((23,6,19,8),fill=P)
@st('CROWN',25,20)
def _(d):
    d.polygon([(2,18),(1,5),(7,10),(12,1),(17,10),(23,5),(22,18)],fill=Y,outline=K); d.line((3,15,21,15),fill=O)
    for x,y in ((1,3),(12,1),(23,3)): d.ellipse((x-1,y-1,x+1,y+1),fill=R)
    d.point([(7,13),(17,13)],fill=B); d.point([(12,12),(12,13)],fill=R)
@st('SMILE',23,23)
def _(d):
    d.ellipse((0,0,22,22),fill=Y,outline=K); d.line((7,7,7,10),fill=K); d.line((15,7,15,10),fill=K); d.arc((5,6,17,17),20,160,fill=K); d.line((3,12,5,12),fill=O); d.line((17,12,19,12),fill=O)
@st('CAT',27,24)
def _(d):
    d.polygon([(2,1),(2,12),(10,6)],fill=O,outline=K); d.polygon([(24,1),(24,12),(16,6)],fill=O,outline=K); d.ellipse((1,4,25,23),fill=O,outline=K); d.polygon([(4,5),(4,9),(7,7)],fill=P); d.polygon([(22,5),(22,9),(19,7)],fill=P); d.line((9,12,9,14),fill=K); d.line((17,12,17,14),fill=K); d.point((13,15),fill=R); d.arc((9,14,13,18),10,170,fill=K); d.arc((13,14,17,18),10,170,fill=K); d.line((2,15,6,16),fill=W); d.line((2,18,6,18),fill=W); d.line((20,16,24,15),fill=W); d.line((20,18,24,18),fill=W); d.line((13,5,13,8),fill=N); d.line((10,6,10,8),fill=N); d.line((16,6,16,8),fill=N)
@st('RABBIT',22,29)
def _(d):
    d.ellipse((3,0,9,15),fill=W,outline=K); d.ellipse((12,0,18,15),fill=W,outline=K); d.line((6,4,6,10),fill=P); d.line((15,4,15,10),fill=P); d.ellipse((0,10,21,28),fill=W,outline=K); d.line((7,17,7,19),fill=K); d.line((14,17,14,19),fill=K); d.line((10,21,11,21),fill=R); d.line((10,22,10,23),fill=K); d.line((3,21,5,21),fill=P); d.line((16,21,18,21),fill=P)
@st('CHICK',23,23)
def _(d):
    d.ellipse((1,3,21,22),fill=Y,outline=K); d.line((10,0,11,3),fill=K); d.line((13,0,11,3),fill=K); d.line((7,10,7,11),fill=K); d.line((15,10,15,11),fill=K); d.polygon([(9,12),(13,12),(11,15)],fill=O); d.arc((-2,11,5,18),280,80,fill=O); d.arc((17,11,24,18),100,260,fill=O); d.line((5,13,6,13),fill=P); d.line((16,13,17,13),fill=P)
@st('BERRY',21,24)
def _(d):
    d.polygon([(1,8),(5,5),(15,5),(19,8),(18,14),(10,23),(2,14)],fill=R,outline=K); d.polygon([(4,6),(10,2),(16,6),(13,9),(10,7),(7,9)],fill=G,outline=K); d.line((10,0,10,3),fill=G)
    for x,y in ((6,11),(10,12),(14,11),(8,15),(12,15),(10,19)): d.point((x,y),fill=Y)
@st('CHERRY',24,23)
def _(d):
    d.line((6,13,15,1),fill=G); d.line((17,13,15,1),fill=G); d.polygon([(15,1),(22,1),(20,6)],fill=L,outline=G); d.ellipse((0,11,11,22),fill=R,outline=K); d.ellipse((12,11,23,22),fill=R,outline=K); d.line((3,14,4,13),fill=W); d.line((15,14,16,13),fill=W)
@st('CASS',30,20)
def _(d):
    d.rectangle((0,0,29,19),fill=S,outline=K); d.rectangle((3,3,26,12),fill=W); d.rectangle((3,3,26,5),fill=R); d.rectangle((8,7,21,11),fill=K); d.ellipse((9,7,13,11),fill=W); d.ellipse((16,7,20,11),fill=W); d.polygon([(8,19),(10,15),(19,15),(21,19)],fill=B,outline=K)
@st('PHONES',26,24)
def _(d):
    d.arc((3,1,22,22),180,360,fill=K,width=3); d.arc((4,2,21,21),180,360,fill=R); d.rounded_rectangle((0,11,7,22),2,fill=R,outline=K); d.rounded_rectangle((18,11,25,22),2,fill=R,outline=K); d.line((2,13,2,18),fill=P); d.line((20,13,20,18),fill=P)
@st('SAY',29,23)
def _(d):
    d.rounded_rectangle((0,0,28,16),4,fill=W,outline=K); d.polygon([(6,16),(6,22),(12,16)],fill=W,outline=K); d.line((7,16,11,16),fill=W)
    for x in (8,14,20): d.rectangle((x-1,7,x+1,9),fill=K)
@st('BANG',11,25)
def _(d):
    d.polygon([(1,2),(3,0),(7,0),(9,2),(7,16),(3,16)],fill=R,outline=K); d.ellipse((2,18,8,24),fill=R,outline=K); d.line((3,3,4,9),fill=P)
@st('SHINE',21,21)
def _(d):
    d.polygon(star(10,10,10,3,4),fill=W,outline=B); d.polygon(star(10,10,6,2,4),fill=S); d.point((10,10),fill=W)
@st('PAW',22,20)
def _(d):
    d.ellipse((5,9,16,19),fill=N)
    for e in ((0,6,4,12),(5,0,9,7),(12,0,16,7),(17,6,21,12)): d.ellipse(e,fill=N)
@st('BUS',30,22)
def _(d):
    d.rounded_rectangle((0,1,29,17),3,fill=O,outline=K); d.rectangle((3,4,8,9),fill=S,outline=K); d.rectangle((11,4,16,9),fill=S,outline=K); d.rectangle((19,4,26,9),fill=S,outline=K); d.line((1,12,28,12),fill=W); d.ellipse((4,14,10,20),fill=K); d.ellipse((19,14,25,20),fill=K); d.point([(7,17),(22,17)],fill=W); d.rectangle((26,13,28,14),fill=Y)
# The teacher's stamp of a diary page, in ink on whatever lies below: no rim.
GLYPHS={
'CHAM':["...#....#..",".#####..#..","...#....#..","..#.#...###",".#...#..#..","........#..","..#######..","..#.....#..","..#.....#..","..#######.."],
'JAL':[".#####..#..","...#....#..","..#.#...###",".#...#..#..","........#..","..#######..","........#..","..#######..","..#........","..#######.."],
'HAET':["...#...#.#.",".#####.#.#.","..###..###.",".#...#.#.#.","..###..#.#.",".......#.#.","...#...#...","...#...#...","..#.#.#.#..",".#...#...#."],
'EO':["........#..","..###...#..",".#...#..#..",".#...####..",".#...#..#..",".#...#..#..","..###...#..","........#..","........#..","........#.."],
'YO':["...####....","..#....#...","..#....#...","..#....#...","...####....","...........","...#..#....","...#..#....","...#..#....",".#########."],
'V':["#...#","#...#","#...#","#...#",".#.#.",".#.#.","..#.."],'E':["####","#...","#...","###.","#...","#...","####"],
'R':["####.","#...#","#...#","####.","#.#..","#..#.","#...#"],'Y':["#...#","#...#",".#.#.","..#..","..#..","..#..","..#.."],
'G':[".####","#....","#....","#..##","#...#","#...#",".####"],'O':[".###.","#...#","#...#","#...#","#...#","#...#",".###."],
'D':["####.","#...#","#...#","#...#","#...#","#...#","####."]}
def write(d,x,y,words,gap):
    for w in words:
        g=GLYPHS[w]
        for j,r in enumerate(g):
            for i,c in enumerate(r):
                if c=='#': d.point((x+i,y+j),fill=R)
        x+=len(g[0])+gap
def seal(d):
    d.ellipse((0,0,47,47),outline=R,width=2); d.ellipse((4,4,43,43),outline=R)
def worn(d):
    # where the rubber did not touch
    for x,y in ((9,3),(10,3),(38,42),(39,41),(46,20),(46,21),(1,30),(17,23),(33,37),(28,13),(12,30)): d.point((x,y),fill=(255,0,255))
BARE=('GOOD','WELL')
@st('GOOD',48,48)
def _(d):
    seal(d); write(d,12,12,('CHAM','JAL'),2); write(d,7,26,('HAET','EO','YO'),1); worn(d)
@st('WELL',48,48)
def _(d):
    seal(d); write(d,12,13,('V','E','R','Y'),2); write(d,12,25,('G','O','O','D'),1); worn(d)
    d.polygon(star(24,38,4,2),fill=R)
def rim(im):
    # one white pixel around, so that a stamp reads on any picture
    w,h=im.size; o=Image.new('RGB',(w+2,h+2),(255,0,255));
    for y in range(h):
        for x in range(w):
            if im.getpixel((x,y))!=(255,0,255):
                for dx in (-1,0,1):
                    for dy in (-1,0,1): o.putpixel((x+1+dx,y+1+dy),W)
    for y in range(h):
        for x in range(w):
            if im.getpixel((x,y))!=(255,0,255): o.putpixel((x+1,y+1),im.getpixel((x,y)))
    return o
rev={v:k for k,v in pal.items()}
here=os.path.dirname(os.path.abspath(__file__))+'/../studio.twl/'
show=sys.argv[1] if len(sys.argv)>1 else None
def emit(items,prefix,path,sheetname,bg):
    sheet=Image.new('RGB',(1000,620),bg); x=y=8; row=0
    out=['// Written by tools/drawer_art.py: one letter a pixel, "." is clear.\n']
    for n,im in items:
        rows=[''.join('.' if im.getpixel((i,j))==(255,0,255) else rev[im.getpixel((i,j))] for i in range(im.width)) for j in range(im.height)]
        out.append('[%s%s] = {%d, %d,\n'%(prefix,n,im.width,im.height)+'\n'.join('    "%s"'%r for r in rows)+'},\n')
        if x+im.width*3>990: x=8; y+=row+10; row=0
        for j in range(im.height):
            for i in range(im.width):
                c=im.getpixel((i,j))
                if c!=(255,0,255): sheet.paste(c,(x+i*3,y+j*3,x+i*3+3,y+j*3+3))
        x+=im.width*3+12; row=max(row,im.height*3)
    if show: sheet.save(show+'/'+sheetname)
    open(here+path,'w',newline='\n').write(''.join(out))
emit(icons.items(),'IC_','icons.inc','sheet.png',(226,234,241))
emit([(k,v if k in BARE else rim(v)) for k,v in ST.items()],'ST_','stamps.inc','stamps.png',(170,200,160))
