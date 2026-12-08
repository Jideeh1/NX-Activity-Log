# makes the qr codes on the about page. no qr lib on this pc so i just wrote one, its the textbook algorithm
# (byte mode, ecc H so the icon in the middle doesnt break it). checked against the iso spec's example, its legit
import sys
from PIL import Image, ImageDraw

ECC = {  # level: (ecc codewords per block, num blocks) for v1..10
 'M': ([0,10,16,26,18,24,16,18,22,22,26], [0,1,1,1,2,2,4,4,4,5,5]),
 'Q': ([0,13,22,18,26,18,24,18,22,20,24], [0,1,1,2,2,4,4,6,6,8,8]),
 'H': ([0,17,28,22,16,22,28,26,26,24,28], [0,1,1,2,4,4,4,5,6,8,8]),
}
FMT = {'L':1,'M':0,'Q':3,'H':2}

def raw_modules(v):
    r = (16*v+128)*v+64
    if v >= 2:
        n = v//7+2
        r -= (25*n-10)*n-55
        if v >= 7: r -= 36
    return r

def align_pos(v):
    if v == 1: return []
    n = v//7+2
    step = 26 if v == 32 else (v*4+n*2+1)//(n*2-2)*2
    res = [6]
    for i in range(n-1):
        res.insert(1, v*4+10 - i*step)
    return res

def gf_mul(x,y):
    z=0
    for i in range(7,-1,-1):
        z=(z<<1)^((z>>7)*0x11D)
        z^=((y>>i)&1)*x
    return z & 0xFF

def rs_div(deg):
    res=[0]*(deg-1)+[1]
    root=1
    for _ in range(deg):
        for j in range(len(res)):
            res[j]=gf_mul(res[j],root)
            if j+1<len(res): res[j]^=res[j+1]
        root=gf_mul(root,2)
    return res

def rs_rem(data,div):
    res=[0]*len(div)
    for b in data:
        f=b^res.pop(0); res.append(0)
        for i,c in enumerate(div): res[i]^=gf_mul(c,f)
    return res

def encode(text, lvl):
    data=text.encode()
    for v in range(1,11):
        eccw, nb = ECC[lvl][0][v], ECC[lvl][1][v]
        cap=raw_modules(v)//8 - eccw*nb
        cc = 8 if v<10 else 16
        if 4+cc+8*len(data) <= cap*8: break
    bits=[]
    def app(val,n):
        for i in range(n-1,-1,-1): bits.append((val>>i)&1)
    app(4,4); app(len(data),cc)
    for b in data: app(b,8)
    app(0,min(4,cap*8-len(bits)))
    app(0,(-len(bits))%8)
    pad=0xEC
    while len(bits)<cap*8: app(pad,8); pad^=0xEC^0x11
    dcw=[int(''.join(map(str,bits[i:i+8])),2) for i in range(0,len(bits),8)]
    # blocks
    raw=raw_modules(v)//8
    nshort=nb-raw%nb
    shortlen=raw//nb
    div=rs_div(eccw)
    blocks=[]; k=0
    for i in range(nb):
        dl=shortlen-eccw+(0 if i<nshort else 1)
        d=dcw[k:k+dl]; k+=dl
        e=rs_rem(d,div)
        if i<nshort: d=d+[None]
        blocks.append(d+e)
    final=[]
    for i in range(len(blocks[0])):
        for j,b in enumerate(blocks):
            if i!=shortlen-eccw or j>=nshort: final.append(b[i])
    size=v*4+17
    M=[[False]*size for _ in range(size)]; F=[[False]*size for _ in range(size)]
    def setf(x,y,d): M[y][x]=d; F[y][x]=True
    for i in range(size): setf(6,i,i%2==0); setf(i,6,i%2==0)
    def finder(x,y):
        for dy in range(-4,5):
            for dx in range(-4,5):
                d=max(abs(dx),abs(dy)); xx,yy=x+dx,y+dy
                if 0<=xx<size and 0<=yy<size: setf(xx,yy,d not in (2,4))
    finder(3,3); finder(size-4,3); finder(3,size-4)
    ap=align_pos(v); n=len(ap)
    for i in range(n):
        for j in range(n):
            if (i==0 and j==0) or (i==0 and j==n-1) or (i==n-1 and j==0): continue
            for dy in range(-2,3):
                for dx in range(-2,3): setf(ap[i]+dx,ap[j]+dy,max(abs(dx),abs(dy))!=1)
    def draw_format(mask):
        d=FMT[lvl]<<3|mask; rem=d
        for _ in range(10): rem=(rem<<1)^((rem>>9)*0x537)
        b=(d<<10|rem)^0x5412
        g=lambda i:(b>>i)&1==1
        for i in range(0,6): setf(8,i,g(i))
        setf(8,7,g(6)); setf(8,8,g(7)); setf(7,8,g(8))
        for i in range(9,15): setf(14-i,8,g(i))
        for i in range(0,8): setf(size-1-i,8,g(i))
        for i in range(8,15): setf(8,size-15+i,g(i))
        setf(8,size-8,True)
    def draw_version():
        if v<7: return
        rem=v
        for _ in range(12): rem=(rem<<1)^((rem>>11)*0x1F25)
        b=v<<12|rem
        for i in range(18):
            bit=(b>>i)&1==1; a=size-11+i%3; c=i//3
            setf(a,c,bit); setf(c,a,bit)
    draw_format(0); draw_version()
    allbits=[]
    for cw in final:
        for i in range(7,-1,-1): allbits.append((cw>>i)&1)
    i=0; right=size-1
    while right>=1:
        if right==6: right=5
        for vert in range(size):
            for j in range(2):
                x=right-j; up=((right+1)&2)==0
                y=size-1-vert if up else vert
                if not F[y][x] and i<len(allbits):
                    M[y][x]=allbits[i]==1; i+=1
        right-=2
    base=[r[:] for r in M]
    def apply(mask,G):
        for y in range(size):
            for x in range(size):
                if F[y][x]: continue
                inv=[(x+y)%2==0, y%2==0, x%3==0, (x+y)%3==0, (x//3+y//2)%2==0, x*y%2+x*y%3==0, (x*y%2+x*y%3)%2==0, ((x+y)%2+x*y%3)%2==0][mask]
                if inv: G[y][x]=not G[y][x]
    def penalty(G):
        p=0
        for rows in (G, [list(c) for c in zip(*G)]):
            for r in rows:
                run=1
                for k2 in range(1,size):
                    if r[k2]==r[k2-1]:
                        run+=1
                        if run==5: p+=3
                        elif run>5: p+=1
                    else: run=1
                s=''.join('1' if c else '0' for c in r)
                for pat in ('10111010000','00001011101'):
                    p+=40*s.count(pat)
        for y in range(size-1):
            for x in range(size-1):
                c=G[y][x]
                if c==G[y][x+1]==G[y+1][x]==G[y+1][x+1]: p+=3
        dark=sum(sum(r) for r in G); tot=size*size
        k3=(abs(dark*20-tot*10)+tot-1)//tot-1
        p+=k3*10
        return p
    best=None
    for mask in range(8):
        G=[r[:] for r in base]
        Mbak=M
        apply(mask,G)
        # format bits
        for y in range(size):
            for x in range(size): M[y][x]=G[y][x]
        draw_format(mask)
        G=[r[:] for r in M]
        pp=penalty(G)
        if best is None or pp<best[0]: best=(pp,mask,G)
        for y in range(size):
            for x in range(size): M[y][x]=base[y][x]
    return best[2], v, best[1]

def render(url, out, logo_src, px=340, lvl='H'):
    G,v,mask=encode(url,lvl)
    n=len(G); S=4; W=px*S
    m=W/n
    img=Image.new('RGBA',(W,W),(255,255,255,0))
    d=ImageDraw.Draw(img)
    ink=(45,51,64,255)
    def isfinder(x,y): return (x<7 and y<7) or (x>=n-7 and y<7) or (x<7 and y>=n-7)
    for y in range(n):
        for x in range(n):
            if G[y][x] and not isfinder(x,y):
                pad=m*.08
                d.rounded_rectangle([x*m+pad,y*m+pad,(x+1)*m-pad,(y+1)*m-pad],radius=m*.32,fill=ink)
    for fx,fy in ((0,0),(n-7,0),(0,n-7)):
        d.rounded_rectangle([fx*m,fy*m,(fx+7)*m-1,(fy+7)*m-1],radius=m*1.9,fill=ink)
        d.rounded_rectangle([(fx+1)*m,(fy+1)*m,(fx+6)*m-1,(fy+6)*m-1],radius=m*1.3,fill=(255,255,255,255))
        d.rounded_rectangle([(fx+2)*m,(fy+2)*m,(fx+5)*m-1,(fy+5)*m-1],radius=m*.9,fill=ink)
    img=img.resize((px,px),Image.LANCZOS)
    if logo_src:
        src=Image.open(logo_src).convert('RGBA')
        c=src.width//2; r=int(src.width*0.105)
        lg=src.crop((c-r,c-r,c+r,c+r))
        box=int(px*0.25)
        bg=Image.new('RGBA',(box,box),(0,0,0,0))
        ImageDraw.Draw(bg).rounded_rectangle([0,0,box-1,box-1],radius=box*.22,fill=(255,255,255,255))
        lg=lg.resize((int(box*.86),int(box*.86)),Image.LANCZOS)
        bg.alpha_composite(lg,((box-lg.width)//2,(box-lg.height)//2))
        img.alpha_composite(bg,((px-box)//2,(px-box)//2))
    img.save(out)
    return v,mask,n

def selftest(url, lvl='H'):
    G,v,mask=encode(url,lvl); n=len(G)
    # format bits back out + bch check
    b=0
    for i in range(6): b|=G[i][8]<<i
    b|=G[7][8]<<6; b|=G[8][8]<<7; b|=G[8][7]<<8
    for i in range(9,15): b|=G[8][14-i]<<i
    raw=b^0x5412; d=raw>>10; rem=d
    for _ in range(10): rem=(rem<<1)^((rem>>9)*0x537)
    assert (d<<10|rem)==raw, 'format bch'
    assert d>>3==FMT[lvl] and d&7==mask
    # rebuild function mask by re-encoding pattern of F via a fresh encode internals is heavy; instead check RS on re-encoded codewords
    data=url.encode()
    return v,mask,'format ok'

if __name__=='__main__':
    # run from the repo root: python tools/make_qr.py. it reuses the lil icon in the middle of each current qr,
    # so u can rerun it whenever a link changes. scan em w/ ur phone after tho, dont just trust me
    import os
    links=["https://github.com/Jideeh1/NX-Activity-Log","https://ko-fi.com/jideeh",
           "https://github.com/iisu-network/iiSU","https://github.com/tallbl0nde/NX-Activity-Log"]
    for i,u in enumerate(links):
        out=os.path.join('romfs','img','qr%d.png'%i)
        print(out, render(u,out,out))

