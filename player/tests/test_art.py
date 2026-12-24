#!/usr/bin/env python3
"""Generate images from known samples and independently check BGR555 output."""
import os
from pathlib import Path
import struct
import subprocess
import zlib
import numpy as np
from PIL import Image, ImageDraw

os.chdir(Path(__file__).resolve().parent / "build")
Path("art").mkdir(exist_ok=True)
os.chdir("art")

BG = 0xe08b
bg = np.array([(BG >> s) & 31 for s in (0,5,10)],dtype=np.uint32)
bg = bg*8 + bg//4
sig = b"\x89PNG\r\n\x1a\n"

def chunk(tag, data):
    return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data))

def header(w,h,b,k,i=0):
    return sig+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,b,k,0,0,i))

def encode_row(row, prev, stride, mode):
    data = np.frombuffer(row, dtype=np.uint8).astype(np.int32)
    a = np.roll(data,stride)
    a[:stride] = 0
    b = np.frombuffer(prev, dtype=np.uint8).astype(np.int32)
    c = np.roll(b,stride)
    c[:stride] = 0
    if mode == 4:
        choices = np.stack([a,b,c])
        best = np.abs(a+b-c-choices).argmin(axis=0)
        pred = choices[best,np.arange(data.size)]
    else:
        pred = (0,a,b,(a+b)//2)[mode]
    return bytes([mode])+(data-pred).astype(np.uint8).tobytes()

def render(w,h,box,colors):
    rgb = (colors[:,:,:3]*colors[:,:,3:]+bg*(255-colors[:,:,3:])+127)//255
    dw = max(1,(w*box + max(w,h)//2)//max(w,h))
    dh = max(1,(h*box + max(w,h)//2)//max(w,h))
    dst = np.full((box,box),BG,dtype="<u2")
    for y in range(dh):
        for x in range(dw):
            a,b = x*w//dw,y*h//dh
            region = rgb[b:max(b+1,(y+1)*h//dh),a:max(a+1,(x+1)*w//dw)]
            pix = (region.sum(axis=(0,1))//(region.size//3)*31+127)//255
            dst[(box-dh)//2+y,(box-dw)//2+x] = int(pix@[1,32,1024]) | 0x8000
    return dst.tobytes()

def png(w,h,kind,depth,trans,split):
    rng = np.random.default_rng(w*17+kind+depth)
    nc = {0:1,2:3,3:1,4:2,6:4}[kind]
    pixels = rng.integers(0,1<<depth,(h,w,nc),dtype=np.uint32)
    extra = b""
    if kind == 3:
        table = rng.integers(0,256,(1<<depth,4),dtype=np.uint32)
        table[-1,3] = 255
        extra = chunk(b"PLTE",table[:,:3].astype('u1').tobytes())
        extra += chunk(b"tRNS",table[:-1,3].astype('u1').tobytes())
        rgba = table[pixels[:,:,0]]
    else:
        if trans:
            pixels[::2,::3] = pixels[0,0]
            extra = chunk(b"tRNS",pixels[0,0].astype(">u2").tobytes())
        values = pixels >> 8 if depth==16 else pixels*(255//((1<<depth)-1))
        rgba = np.full((h,w,4),255,dtype=np.uint32)
        rgba[:,:,:3] = values[:,:,:3] if nc>=3 else values[:,:,:1]
        if kind in (4,6):
            rgba[:,:,3] = values[:,:,-1]
        if trans:
            rgba[:,:,3][(pixels==pixels[0,0]).all(axis=2)] = 0
    if depth < 8:
        packed = np.packbits(((pixels >> np.arange(depth-1,-1,-1)) & 1).reshape(h,-1),axis=1)
    else:
        packed = pixels.astype(">u2" if depth==16 else "u1")
    prev = bytes((w*nc*depth+7)//8)
    data = bytearray()
    for y, arr in enumerate(packed):
        line = arr.tobytes()
        data += encode_row(line,prev,(nc*depth+7)//8,y%5)
        prev = line
    compressed = zlib.compress(data,6)
    image = header(w,h,depth,kind)+extra+chunk(b"tEXt",b"Artist\0"+b"x"*5000)
    for p in range(0,len(compressed),split):
        image += chunk(b"IDAT",compressed[p:p+split])
    return image+chunk(b"IEND",b""), rgba

def scene(w,h):
    """Something like the cover of a record: a soft sky, hard edges, small type, some grain."""
    y,x = np.mgrid[0:h,0:w]
    rng = np.random.default_rng(w+h)
    a = np.stack([90+100*y/h,60+90*x/w,200-120*y/h],axis=2)+rng.normal(0,6,(h,w,1))
    image = Image.fromarray(a.clip(0,255).astype(np.uint8))
    draw = ImageDraw.Draw(image)
    draw.ellipse([w*.2,h*.25,w*.75,h*.8],fill=(236,196,60),outline=(20,20,30),width=max(1,w//90))
    draw.polygon([(w*.1,h*.95),(w*.5,h*.4),(w*.95,h*.95)],fill=(24,90,70))
    for i in range(9):
        draw.text((w*.05,h*(.03+i*.03)),"THE LONG WAY HOME  1998  STEREO",fill=(250,250,245))
    return image

scenes = []

def record(name,box,expected=None,offset=0,length=0,ok=1):
    ref = "-" if expected is None else name+".out"
    if expected is not None:
        Path(ref).write_bytes(expected)
    print(name,offset,length,box,ok,ref,file=manifest)

with open("expect.txt","w") as manifest:
    for k, depths in [(0,[1,2,4,8,16]),(2,[8,16]),(3,[1,2,4,8]),(4,[8,16]),(6,[8,16])]:
        for d in depths:
            for large in (False, True):
                w,h,box,split = (313,183,64,4093) if large else (11,17,29,1)
                img,palette = png(w,h,k,d,k in (0,2) and not large,split)
                name = f"c{k}-{d}-{box}.bin"
                start = 4609 if large else 0
                Path(name).write_bytes(bytes(start)+img+b"suffix")
                record(name,box,render(w,h,box,palette),start,len(img))
    for w,h,box in [(1,257,128),(501,233,1),(61,61,64),(65,54,64),(8192,2,7),(2,8192,9)]:
        img, colors = png(w,h,6,16,False,1307)
        name = f"edges-{w}.png"
        Path(name).write_bytes(img)
        record(name,box,render(w,h,box,colors))
    for w,h in [(3000,3000),(301,177),(183,199),(17,17),(1,511),(811,1643)]:
        name = f"photo-{w}-{h}.jpg"
        Image.new("RGB",(w,h),(201,54,39)).save(name,quality=90)
        record(name,96)
    # Pictures with something in them, in every kind of sampling and at every size of
    # the blocks: compared with a full decode and the same mean over the pixels.
    # A quarter of the size (box * 4 <= longest side < box * 8) is read a quicker way.
    for w,h,box,how in [(500,500,96,{"subsampling":2}),(500,500,96,{"subsampling":0}),(500,333,96,{"subsampling":1}),
                        (600,600,128,{"subsampling":2,"restart_marker_blocks":7}),(499,731,96,{"subsampling":2,"restart_marker_rows":1}),
                        (640,480,96,{"mode":"L"}),(1000,1000,96,{"subsampling":2}),(300,300,96,{"subsampling":2}),
                        (150,120,96,{"subsampling":0}),(1400,1400,96,{"subsampling":2})]:
        how = dict(how)
        seen = scene(w,h).convert(how.pop("mode","RGB"))
        name = f"scene-{len(scenes)}.jpg"
        seen.save(name,quality=90,**how)
        colors = np.asarray(Image.open(name).convert("RGBA")).astype(np.uint32)
        Path(name+".out").write_bytes(render(w,h,box,colors))
        print(name,0,0,box,1,"~"+name+".out",file=manifest)
        scenes.append(name)
    Image.new("RGB",(31,29)).save("progressive.jpg",progressive=True)
    record("progressive.jpg",64,ok=0)
    img, colors = png(95,97,6,8,False,127)
    Path("cover.png").write_bytes(img)
    Path("fake.mp3").write_bytes(b"x" * 12)
    for length in [1,8,32,80,len(img)-1,len(img)+1,0xffffffff]:
        record("cover.png",66,length=length,ok=0)
    record("cover.png",65,offset=0xffffffff,ok=0)
    head,tail = header(1,1,8,0),chunk(b"IEND",b"")
    valid = zlib.compress(b"\0\2")
    data = chunk(b"IDAT",valid)
    bad_images = [
        img[:-1]+bytes([img[-1]^1]),img[:200]+b"\xff"+img[201:],
        header(8193,1,8,0)+data+tail,header(8192,8000,8,0)+data+tail,
        header(1,1,8,0,1)+data+tail,head+chunk(b"ABCD",b"")+data+tail,
        head+chunk(b"IDAT",zlib.compress(b"\5\2"))+tail,
        head+chunk(b"IDAT",zlib.compress(b"\0\2\5"))+tail,
        head+chunk(b"IDAT",valid[:-1]+b"\xff")+tail,
        head+data+data+tail,head+tail,head+chunk(b"IDAT",valid+b"z")+tail,
        header(1,1,8,3)+data+tail,header(1,1,8,3)+chunk(b"PLTE",b"\0"*6)+data+tail,
        head+chunk(b"IDAT",valid[:2])+chunk(b"tEXt",b"a\0b")+chunk(b"IDAT",valid[2:])+tail,
        head+chunk(b"tRNS",b"\xff")+data+tail,
        head+chunk(b"tRNS",b"\0\x09")*2+data+tail,head+chunk(b"IHDR",b"a")+data+tail,
    ]
    for i, b in enumerate(bad_images):
        name = f"bad{i}.png"
        Path(name).write_bytes(b)
        record(name,92,ok=0)
subprocess.run(["../test_art"],check=True)
