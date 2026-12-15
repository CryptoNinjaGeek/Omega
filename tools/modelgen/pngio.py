"""Minimal dependency-free PNG reader/writer (enough for the colormap atlases)."""
import zlib,struct
def read_png(path):
    b=open(path,'rb').read(); p=8; idat=b''; plte=None
    while p<len(b):
        l,t=struct.unpack('>I4s',b[p:p+8]); d=b[p+8:p+8+l]; p+=12+l
        if t==b'IHDR': w,h,bd,ct=struct.unpack('>IIBB',d[:10])
        elif t==b'IDAT': idat+=d
        elif t==b'PLTE': plte=d
    raw=zlib.decompress(idat); bpp={6:4,2:3,3:1,4:2,0:1}[ct]; stride=w*bpp
    rows=[]; prev=bytearray(stride); i=0
    for y in range(h):
        f=raw[i]; line=bytearray(raw[i+1:i+1+stride]); i+=1+stride
        for x in range(stride):
            a=line[x-bpp] if x>=bpp else 0; c=prev[x-bpp] if x>=bpp else 0; up=prev[x]
            if f==1: line[x]=(line[x]+a)&255
            elif f==2: line[x]=(line[x]+up)&255
            elif f==3: line[x]=(line[x]+((a+up)>>1))&255
            elif f==4:
                pp=a+up-c; pa,pb,pc=abs(pp-a),abs(pp-up),abs(pp-c)
                pr=a if pa<=pb and pa<=pc else (up if pb<=pc else c); line[x]=(line[x]+pr)&255
        rows.append(bytes(line)); prev=line
    def px(x,y):
        r=rows[y]
        if ct==3: k=r[x]; return tuple(plte[k*3:k*3+3])
        return tuple(r[x*bpp:x*bpp+3])
    return w,h,px


def write_png(path, w, h, rgb_rows):
    """Write an 8-bit RGB PNG. rgb_rows: list of h bytes objects, each w*3 long."""
    raw = b''.join(b'\x00' + bytes(r) for r in rgb_rows)

    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)

    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(raw, 9)))
        f.write(chunk(b'IEND', b''))
