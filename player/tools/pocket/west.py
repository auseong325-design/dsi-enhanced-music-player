"""Five small-screen adaptations. Draw each sprite in its native coordinate system."""
import math
from .paint import alpha, blend

STEEL = ["ffffff", "dedede", "b4b5b6", "ebebeb"]
CHROME = ["fffef0", "8e887e", "fffdee", "555666", "cfd9de", "ffffff"]
BLUE = ["98cbff", "1765ea", "0844c5", "2a92ff"]


# A private pack may supply a local wallpaper at build time. The default
# generator has no external dependencies beyond the existing drawing tools.
local_wallpaper = None


def hills(c, w, h):
    if local_wallpaper is not None:
        from PIL import ImageOps
        c.im.alpha_composite(ImageOps.fit(local_wallpaper, c.im.size))
        return
    c.box(0, 0, w, h, ["1352c8", "3697fc", "bceaff", "ffffff"])
    for x, y, k in ((.02,.34,1),(.42,.22,.6),(.86,.39,.8),(.65,.1,.4)):
        for dx, dy, r in ((0,0,10),(9,-5,8),(17,-6,10),(27,0,6),(37,1,3)):
            c.oval(x*w+dx*k, y*h+dy*k, r*k*1.5, r*k*.75, ["fffefa","e4f4ff","a5d2fa"])
    c.oval(w*.97,h*1.05,w*.8,h*.51,["89b83c","3c842b","214c32"])
    c.oval(w*.17,h*1.14,w*.92,h*.6,["cadd48","78b42a","519226","3a712a"])
    for j in range(80):
        x = (j*53)%w
        y = .69*h + (j*7)%(h*.28)
        if x < w*.7:
            c.line([(x,y),(x+1,y-1)],alpha("f5ee80",90),.5)


def checker(c, w, y, n):
    for x in range(0,w,n):
        for row in range(2):
            c.box(x,y+row*n,n,n, "30232a" if (x//n+row)%2 else "fff4d7")


def bars(c, x, y, n, step):
    for i in range(n):
        h = round(3+8*abs(math.sin(i*.62+.4)*math.cos(i*.19)))
        for j in range(h):
            c.box(x+i*step,y-3*j,step-1,2, "f42d16" if j>8 else "ffdb17" if j>5 else "49f32b")
        c.box(x+i*step,y-3*h-2,step-1,1,"e2eedf")


def cover(t, folder, side):
    c = t.sheet(96,96)
    if t.id == "ipod":
        c.box(0,0,96,96,["dedede","f8f8f8","c7c7c7"])
        c.box(18,5,60,89,"646464",8)
        c.box(19,5,58,87,["ffffff","f7f7f7","e3e3e3"],7)
        c.box(24,10,48,36,"303334",2)
        c.box(25,11,46,34,"ffffff")
        c.box(25,11,46,5,STEEL)
        c.box(63,12,6,3,"71c038")
        c.box(25,17,46,6,BLUE)
        for j in range(5):
            c.box(27,19+j*5,24-3*j,1.5,"ffffff" if not j else "5d6062")
        c.circle(48,69,20,"c1c1c1")
        c.circle(48,69,19.5,["e5e6e8","d6d7d9"])
        c.circle(48,69,7,"a1a1a1")
        c.circle(48,69,6.5,["ffffff","eeeeee"])
        c.box(44,54,8,1.5,"848688")
        for x,k in ((34,-1),(62,1),(48,1)):
            y=83 if x==48 else 69
            for i in (-1,1):
                c.poly([(x+i-1*k,y-1.5),(x+i+1*k,y),(x+i-1*k,y+1.5)],"73767a")
    elif t.id == "itunes":
        c.box(0,0,96,96,["f7fbff","b9cfe7","e6ecf3"])
        c.oval(46,88,40,5,"99abc1")
        c.circle(43,49,41,"7a889d")
        for i in range(180):
            a = math.pi*i/90
            def point(angle):
                return (43+40*math.cos(angle),49+40*math.sin(angle))
            tint = ("78c5fe","97e6d0","ffeb96","f8b2bb","c2a8fa","83cbff")[i//30]
            c.poly([(43,49),point(a),point(a+.048)],blend(tint,"ffffff",.16+.78*abs(math.sin(3*a))))
        for r in (39,37,15,12):
            c.arc(43,49,r,r,0,360,alpha("728191",145),.65)
        c.circle(43,49,8,"95a4b6")
        c.circle(43,49,7,"e4e8f1")
        for dx,dy,col in [(1,2,"334667"),(0,0,"0c65ae")]:
            for x,y in ((42,70),(78,62)):
                c.oval(x-9+dx,y+dy,13,9,col)
                c.box(x-2+dx,y-51+dy,6,51,col,2)
            c.poly([(40+dx,18+dy),(82+dx,8+dy),(82+dx,22+dy),(40+dx,32+dy)],col)
        for x,y in ((42,70),(78,62)):
            c.oval(x-9,y,12,8,["63deff","0086df","003993"])
            c.oval(x-12,y-4,5,1.8,"caefff")
            c.box(x-1,y-40,2,38,"54caff")
        c.line([(41,19),(81,9)],"9af0ff",2)
        c.line([(42,23),(80,14)],"39b6fb",4)
    elif t.id == "luna":
        hills(c,96,96)
        if local_wallpaper is None:
            for x,y in ((63,42),(77,35),(58,36)):
                c.line([(x-3,y-1),(x,y+1),(x+3,y-2)],"2c5582",1)
    elif t.id == "classicamp":
        c.box(0,0,96,96,["515370","242436","111226"])
        for y in range(4,14,2):
            c.box(4,y,88,1,"d9ac55")
        c.box(4,17,88,74,"07090b",2)
        for y in range(20,88,3):
            c.box(6,y,84,1,"152020")
        bars(c,8,85,20,4)
        bolt = [(54,5),(26,44),(46,41),(33,69),(73,28),(52,32),(68,5)]
        c.poly([(x+2,y+3) for x,y in bolt],"392316")
        c.poly(bolt,"ff9f10")
        c.line(bolt[:3],"fff992",2)
        c.poly([(55,7),(31,40),(50,37),(65,7)],"ffe560")
    else:
        c.box(0,0,96,96,["1d9d9a","a3e6cc","ffeed2"])
        checker(c,96,80,8)
        for w, col in [(74,"622337"),(71,CHROME),(65,["fe4528","ffc14b","fff5a1","ff7a24"]),(52,"bc112c"),(47,CHROME),(42,"401927")]:
            c.box(48-w/2,6+(74-w)/2,w,84-(74-w)/2,col,w/2)
            c.box(48-w/2,47,w,40,col)
        c.circle(48,40,18,"120f1b")
        for r in (17,15,13,11):
            c.arc(48,40,r,r,200,324,"7c6876")
        c.circle(48,40,7,"fa213c")
        c.circle(48,40,2,"fff1c8")
        c.box(25,55,46,29,CHROME,3)
        c.box(28,58,40,24,"472432",2)
        for i in range(6):
            c.line([(28+i*6,58),(38+i*6,81)],"f3c575",1)
            c.line([(37+i*6,58),(28+i*6,81)],"f3c575",1)
        c.box(11,82,74,6,CHROME,2)
        for x,y in ((10,24),(81,15),(89,54),(27,11)):
            c.sparkle(x,y,6)
    if folder:
        c.box(53,64,17,9,"b47414",3)
        c.box(53,68,38,22,"8c4a0e",3)
        c.box(54,69,36,19,["fffaac","ffae27"],2)
    return c.finish((side,side))


def wallpaper(c,t,player):
    if t.id == "ipod":
        c.box(0,0,256,192,["eeeeee","ffffff","f8f8f8","eeeeee"] if player else "ffffff")
        if player:
            c.circle(128,108,77,["b9bbbd","ffffff"])
            c.circle(128,108,76,["dbdcdf","d2d3d6","cbcccf"])
            c.circle(128,108,29,["aaacb0","ffffff"])
            c.circle(128,108,28,["ffffff","f0f0f0"])
            ink="6e7074"
            for k in (-1,1):
                x=128+56*k
                for i in (-4,4):
                    c.poly([(x+i-4*k,103),(x+i+4*k,108),(x+i-4*k,113)],ink)
                c.box(x+9*k-1,103,2,10,ink)
            c.poly([(119,159),(127,164),(119,169)],ink)
            for x in (129,134):
                c.box(x,159,3,10,ink)
            letters = ["10001 11111 10001 10001", "11011 10000 11001 10001",
                       "10101 11110 10101 10001", "10001 10000 10011 10001",
                       "10001 11111 10001 01110"]
            for j,line in enumerate(letters):
                for i,bit in enumerate(line):
                    if bit=="1": c.box(111+i*1.5,47+j*2,1.5,2,ink)
    elif t.id == "itunes":
        c.box(0,0,256,192,["f6f6f6","cecece","aaaaaa","dedede"])
        for y in range(22,192,2):
            c.box(0,y,256,.5,alpha("ffffff",60))
        if player:
            panel(c,t,6,25,244,45,False)
    elif t.id == "luna":
        hills(c,256,192)
        if player:
            c.box(0,22,256,50,"ece9d8")
            c.box(0,71,256,2,"ffffff")
            c.box(0,137,256,16,"ece9d8")
            c.box(0,153,256,39,BLUE)
    elif t.id == "classicamp":
        c.box(0,0,256,192,["41425b","232436","353749"])
        if player:
            c.box(0,74,256,64,"0a0a10")
            for x in (2,164):
                bars(c,x,124,18,5)
            for y in range(132,137,2):
                c.box(3,y,250,1,"c89d4d")
    else:
        c.box(0,0,256,192,["fff5d8","f1d99e","fff4d5"])
        if player:
            c.box(0,73,256,64,["911825","ff6150","ad0d25"])
            checker(c,256,97,9)
            for y in (73,132):
                c.box(0,y,256,5,CHROME)


def panel(c,t,x,y,w,h,art):
    if t.id=="ipod" and not art:
        return
    r = 1 if art or t.id=="classicamp" else 5
    c.box(x,y,w,h,CHROME if t.id=="diner" else [t.edge,"ffffff"],r)
    fill = ["bdc2a6","f2f5db","e4e8cf"] if t.id=="itunes" and not art and h in (45,100,32) else t.panel
    c.box(x+1,y+1,w-2,h-2,fill,r-1)


def trim(c,t):
    if t.id=="luna" and local_wallpaper is not None:
        # The real hillside is dark directly below the position bar.
        c.box(4,135,54,17,alpha("ffffff",225),4)
        c.box(198,135,54,17,alpha("ffffff",225),4)
    if t.id=="ipod":
        return
    if t.id=="itunes":
        c.box(119,108,124,2,"899075",1)
        c.poly([(179,105),(183,109),(179,113),(175,109)],"485143")
    elif t.id=="diner":
        for i in range(14):
            c.circle(123+i*9,108,2.4,["ffdf7a","f94021"])
    else:
        for i in range(21):
            c.box(120+6*i,107,5,4,t.accent,1)


def groove(c,t,x,y,w,h):
    c.box(x,y,w,h,t.edge,3)
    c.box(x+1,y+1,w-2,h-2,["858a8d","eeeeec"] if t.id=="itunes" else t.line,2)


def progress(c,t,w,h):
    if t.id=="classicamp":
        for x in range(0,w,6):
            c.box(x,1,5,h-2,"94ee29")
    else:
        c.box(0,0,w,h,["ffffff",t.accent,t.active],3)


def handle(c,t):
    if t.id=="itunes":
        c.poly([(6,2),(13,9),(6,16),(0,9)],"35382d")
        c.poly([(6,4),(11,9),(6,14),(2,9)],"abb09e")
    else:
        c.box(0,1,13,16,t.edge,3)
        c.box(1,2,11,14,CHROME if t.id=="diner" else ["ffffff",t.play],2)
        c.box(5,5,3,8,t.edge)


def face(c,t,x,y,w,h,on):
    r = min(h/2, {"ipod":3,"classicamp":1,"luna":4,"itunes":6,"diner":11}[t.id])
    c.box(x,y,w,h,t.edge,r)
    fills = {"ipod":["ffffff","f3f3f3","dcdcdc"],"itunes":STEEL,"luna":["ffffff","f4f3ef","dedbd0"],
             "classicamp":["5b5a78","373751","26263c"],"diner":["fffdfa","ffebb6","f6d589"]}
    col = [blend(t.active,"ffffff",.23),t.active,blend(t.active,t.edge,.24)] if on else fills[t.id]
    c.box(x+1,y+1,w-2,h-2,col,max(0,r-1))
    c.box(x+r,y+1,w-2*r,1,alpha("ffffff",140))
    if t.id=="classicamp":
        c.box(x+1,y+1,1,h-2,"9392a6")
    if t.id=="luna" and on:
        c.box(x+3,y+h-3,w-6,2,"ffb73b",1)


def key(t,w,h,on):
    c=t.sheet(w,h)
    face(c,t,0,0,w,h,on)
    return c


def tab(c,t,x,on):
    face(c,t,x,0,63,22,on)


def cap(c,t,x,r,down):
    y=106
    if t.id=="classicamp":
        k=r-2
        c.box(x-k,y-k,k*2,k*2,"090911",2)
        c.box(x-k+1,y-k+1,k*2-2,k*2-2,["61647c","ffffff"] if down else ["ffffff","535765"],1)
        c.box(x-k+3,y-k+3,k*2-6,k*2-6,["abbcc6","d0d8db"] if down else ["dce3e4","98afc0"])
        for i in (-1,0,1):
            c.box(x+4*i-1,y+k-8,2,4,"657082")
        return
    if t.id=="diner":
        c.circle(x,y,r,CHROME)
        c.circle(x,y,r-3,"642333")
        stops=["fc8978","f52838","9d031b","ff4851"]
        r-=4
    elif t.id=="luna":
        c.circle(x,y,r,["ffffff","1859b5","feffff"])
        c.circle(x,y,r-2,"103b85")
        stops=["99dc51","4ca51f","389317"] if x==128 else BLUE
        r-=3
    else:
        c.circle(x,y,r,["8b8b8b","696969","ffffff"])
        stops=["ffffff","f7f7f7","e2e2e2","c0c0c0"]
        r-=1.5
    c.circle(x,y,r,stops[::-1] if down else stops)
    if not down:
        c.oval(x,y-r*.52,r*.76,r*.38,alpha("ffffff",85))


def skip(c,t,x,direction,down):
    cap(c,t,x,24,down)
    y=106+int(down)
    for k in (-5,5):
        a=x+direction*k
        c.poly([(a-5*direction,y-7),(a-5*direction,y+7),(a+5*direction,y)],t.glyph)


def play(c,t,down):
    cap(c,t,128,30,down)
