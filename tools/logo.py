# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Draws the project's symbol, "N2O" (nitrous oxide, the 2 as a subscript) before a shot and burning flag, in the style of
1998: game/opennice.ico and docs/logo.png. Needs Pillow and the font Arial Black of Windows; nothing comes from the game.

    logo.py [--sheet preview.png]
"""
import sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import random, math
def make(S, seed=7):
    rnd=random.Random(seed)
    k=4; W=S*k
    im=Image.new('RGBA',(W,W),(0,0,0,0))
    # flames behind everything: licking shapes from the bottom of the flag
    fl=Image.new('RGBA',(W,W),(0,0,0,0)); fd=ImageDraw.Draw(fl)
    pts=[(rnd.uniform(0.66,0.97),rnd.uniform(0.1,0.62)) for i in range(16)]
    for col,sc in (((190,20,10,255),1.0),((255,105,0,255),0.7),((255,230,60,255),0.42)):
        for fx,fy in pts:
            x,y=W*fx,W*fy; wd=W*0.075*sc; h=W*0.24*sc*(1.2-fy)
            lean=W*0.03*rnd.uniform(-1,1)
            fd.polygon([(x-wd,y),(x-wd*0.6,y-h*0.45),(x+lean,y-h),(x+wd*0.6,y-h*0.45),(x+wd,y),(x,y+wd*0.8)],fill=col)
    # flag, big, waving, behind the lettering
    flag=Image.new('RGBA',(W,W),(0,0,0,0)); g=flag.load()
    n=7; x0,y0,x1,y1=W*0.02,W*0.06,W*0.98,W*0.66
    for y in range(int(y0),int(y1)):
        for x in range(int(x0),int(x1)):
            u=(x-x0)/(x1-x0); wave=math.sin(u*math.pi*2.2)*W*0.035
            yy=y-wave; v=(yy-y0)/(y1-y0)
            if not 0<=v<1: continue
            ci=int(u*n); cj=int(v*n*0.62)
            shade=0.8+0.2*math.cos(u*math.pi*2.2)
            c=(int(240*shade),)*3 if (ci+cj)%2 else (int(30*shade),)*3
            g[x,y]=c+(255,)
    m=flag.split()[3]
    # burnt, ragged lower edge and bullet holes
    md=ImageDraw.Draw(m)
    for i in range(10):
        y=W*(0.02+0.07*i); md.polygon([(W,y-W*0.05),(W*(0.72+rnd.uniform(0,0.08)),y),(W,y+W*0.05)],fill=0)
    holes=[(0.16,0.2),(0.34,0.36),(0.55,0.16),(0.68,0.4)]
    for hx,hy in holes:
        r=W*rnd.uniform(0.025,0.04); md.ellipse((W*hx-r,W*hy-r,W*hx+r,W*hy+r),fill=0)
    flag.putalpha(m)
    # scorch: dark brown edge around cuts
    edge=m.filter(ImageFilter.MinFilter(2*k+1)); scorch=Image.new('RGBA',(W,W),(70,35,10,255)); scorch.putalpha(Image.eval(m,lambda v:v)); 
    burnt=Image.composite(flag,scorch,edge)
    out=Image.new('RGBA',(W,W),(0,0,0,0)); out.paste((0,0,0,255),mask=m.filter(ImageFilter.MaxFilter(k+1)))
    im=Image.alpha_composite(im,out); im=Image.alpha_composite(im,burnt)
    im=Image.alpha_composite(im,fl)
    # chrome N2 in front
    # N and O at full height, the 2 smaller and lower, before them; every glyph has its own chrome
    big=W*(0.50 if S>=32 else 0.54); base=W*0.86
    def chrome(im,t,size,left,foot):
        f=ImageFont.truetype('C:/Windows/Fonts/ariblk.ttf',int(size)); bx=f.getbbox(t,anchor='ls')
        mask=Image.new('L',(W,W),0); ImageDraw.Draw(mask).text((left-bx[0],foot),t,font=f,anchor='ls',fill=255)
        mask=mask.transform((W,W),Image.AFFINE,(1,0.2,-0.2*foot,0,1,0),resample=Image.NEAREST).point(lambda v:255 if v>128 else 0)
        bb=mask.getbbox(); top,bot=bb[1],bb[3]
        grad=Image.new('RGBA',(W,W)); gd=ImageDraw.Draw(grad)
        for y in range(W):
            q=(y-top)/(bot-top)
            if q<0.48: c=(int(150+105*(1-q/0.48)),int(195+60*(1-q/0.48)),255)
            elif q<0.56: c=(30,40,90)
            else:
                u=min(1,(q-0.56)/0.44); c=(int(255-50*u),int(225-95*u),int(130-90*u))
            gd.line((0,y,W,y),fill=c+(255,))
        o=Image.new('RGBA',(W,W),(0,0,0,0)); o.paste((0,0,0,255),mask=mask.filter(ImageFilter.MaxFilter(2*k+1 if 32<=S<256 else 4*k+1 if S>=256 else k+1)))
        im=Image.alpha_composite(im,o)
        ch=Image.new('RGBA',(W,W),(0,0,0,0)); ch.paste(grad,mask=mask); return Image.alpha_composite(im,ch),bb
    im,_=chrome(im,'N',big,W*0.015,base)
    im,bb=chrome(im,'O',big*0.97,W*0.555,base); top=bb[1]
    im,_=chrome(im,'2',big*(0.62 if S>=32 else 0.7),W*0.385,W*0.975)
    if S>=32:
        d=ImageDraw.Draw(im); gx,gy=bb[2]-W*0.12,top+W*0.05; r=W*0.07
        d.polygon([(gx-r,gy),(gx,gy-r*0.2),(gx+r,gy),(gx,gy+r*0.2)],fill=(255,255,255,255)); d.polygon([(gx,gy-r),(gx+r*0.2,gy),(gx,gy+r),(gx-r*0.2,gy)],fill=(255,255,255,255))
    small=im.resize((S,S),Image.BOX)
    a=small.split()[3].point(lambda v:255 if v>110 else 0)
    rgb=small.convert('RGB').quantize(colors=64 if S>=48 else 32,method=Image.MEDIANCUT,dither=Image.Dither.NONE).convert('RGB')
    res=rgb.convert('RGBA'); res.putalpha(a); return res
if __name__=='__main__':
    sizes=(16,24,32,48,96,256)
    imgs={s:make(s) for s in sizes}
    imgs[256].save('game/opennice.ico',sizes=[(s,s) for s in sizes],append_images=[imgs[s] for s in sizes[:-1]])
    imgs[96].resize((288,288),Image.NEAREST).save('docs/logo.png',optimize=True)
    if len(sys.argv)>2 and sys.argv[1]=='--sheet':
        sheet=Image.new('RGBA',(980,540),(192,192,192,255)); x=10
        sheet.paste(imgs[256].resize((512,512)),(10,10),imgs[256].resize((512,512))); x=532
        for s in (96,48): b=imgs[s].resize((s*3,s*3),Image.NEAREST); sheet.paste(b,(x,10),b); x+=s*3+5
        x=532
        for s in (32,24,16): b=imgs[s].resize((s*5,s*5),Image.NEAREST); sheet.paste(b,(x,330),b); x+=s*5+5
        sheet.save(sys.argv[2])
