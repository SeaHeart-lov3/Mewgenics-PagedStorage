"""Build Paged Storage's own small SWF asset sheet."""
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/assets'


class Bits:
    def __init__(self):
        self.bits = []

    def put(self, value, count):
        self.bits.extend((value >> bit) & 1 for bit in reversed(range(count)))

    def bytes(self):
        self.bits.extend([0] * (-len(self.bits) % 8))
        return bytes(sum(self.bits[i + j] << (7 - j) for j in range(8))
                     for i in range(0, len(self.bits), 8))


def width(*values):
    return max(2, max(abs(value).bit_length() + 1 for value in values))


def rect(x0, y0, x1, y1):
    bits = Bits()
    n = width(x0, y0, x1, y1)
    bits.put(n, 5)
    for value in (x0, x1, y0, y1):
        bits.put(value, n)
    return bits.bytes()


def tag(code, body=b''):
    size = len(body)
    return struct.pack('<H', code * 64 + min(size, 63)) + (
        struct.pack('<I', size) if size >= 63 else b''
    ) + body


class Movie:
    def __init__(self):
        # Match the game's own SWF import dependency.
        self.tags = [tag(71, b'fonts.swf\0\1\0\0\0')]
        self.next = 1
        self.exports = []

    def shape(self, points, color, outline=None, thickness=22):
        ident = self.next
        self.next += 1
        coords = [(round(x * 20), round(y * 20)) for x, y in points]
        body = Bits()
        body.put(1, 4)
        body.put(0, 4)
        x, y = coords[0]
        body.put(0, 1)
        body.put(3, 5)
        n = width(x, y)
        body.put(n, 5)
        body.put(x, n)
        body.put(y, n)
        body.put(1, 1)
        for nx, ny in coords[1:] + coords[:1]:
            dx, dy = nx - x, ny - y
            if dx or dy:
                n = width(dx, dy)
                assert n <= 17
                body.put(3, 2)
                body.put(n - 2, 4)
                body.put(1, 1)
                body.put(dx, n)
                body.put(dy, n)
            x, y = nx, ny
        body.put(0, 6)
        shape = struct.pack('<H', ident) + rect(-20, -400, 22000, 22000)
        shape += b'\x01\x00' + bytes(color) + b'\x00' + body.bytes()
        self.tags.append(tag(32, shape))
        return ident

    def sprite(self, name, parts):
        ident = self.next
        self.next += 1
        body = struct.pack('<HH', ident, 1)
        for depth, part in enumerate(parts, 1):
            if isinstance(part,tuple):
                matrix = Bits()
                matrix.put(0, 2)  # No scale or rotation.
                dy = part[2] * 20
                n = width(0, dy) if dy else 0
                matrix.put(n, 5)
                if n:
                    matrix.put(0, n)
                    matrix.put(dy, n)
                body += tag(26,b'\x26'+struct.pack('<HH',depth,part[0])+matrix.bytes()+part[1].encode()+b'\0')
            else:
                body += tag(26,b'\x06'+struct.pack('<HH',depth,part)+b'\0')
        body += tag(1) + tag(0)
        self.tags.append(tag(39, body))
        self.exports.append((ident, name))
        return ident

    def field(self,w,h,size,color,dy=0):
        # Native font class from fonts.swf. No font outlines are copied.
        ident=self.next
        self.next+=1
        body=struct.pack('<H',ident)+rect(0,0,w*20,h*20)
        body+=struct.pack('>H',0x8cb1)+b'Edmundm\0'+struct.pack('<H',size*20)+bytes(color)
        body+=struct.pack('<BHHHh',2,0,0,0,0)+b'\0\0'
        self.tags.append(tag(37,body))
        return (ident,'value',dy)

    def write(self, path):
        exports = struct.pack('<H', len(self.exports))
        for ident, name in self.exports:
            exports += struct.pack('<H', ident) + name.encode() + b'\x00'
        body = rect(0, 0, 22000, 22000) + struct.pack('<HH', 24 * 256, 1)
        body += tag(69, struct.pack('<I', 8)) + b''.join(self.tags)
        body += tag(76, exports) + tag(1) + tag(0)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'FWS\x0a' + struct.pack('<I', len(body) + 8) + body)


movie = Movie()
# Encode the approved transparent sprite as native SWF solid-fill paths.
# This player uses vector shapes in its UI sprite library.
def button_geometry():
    import cv2
    import numpy as np
    source = ROOT / "design/grid-sort-button-v2.png"
    rgba = cv2.imdecode(np.frombuffer(source.read_bytes(), np.uint8), cv2.IMREAD_UNCHANGED)
    h, w, channels = rgba.shape
    assert channels == 4
    gray = cv2.cvtColor(rgba, cv2.COLOR_BGRA2GRAY)
    opaque = rgba[:, :, 3] >= 128
    pieces = []
    for mask, tone in [(opaque, 34), (opaque & (gray > 82), 150),
                       (opaque & (gray > 82) & (gray < 131), 114)]:
        contours, tree = cv2.findContours(mask.astype(np.uint8), cv2.RETR_CCOMP, cv2.CHAIN_APPROX_SIMPLE)
        for i, path in enumerate(contours):
            if cv2.contourArea(path) < w*h*0.00018:
                continue
            shade = tone if tree[0, i, 3] < 0 else 24
            coords = cv2.approxPolyDP(path, w*0.002, True)
            if len(coords) < 3:
                continue
            if cv2.contourArea(coords, oriented=True) < 0:
                coords = coords[::-1]
            points = [(float(x)*1000/w, float(y)*1000/h) for x,y in coords[:,0]]
            # house.swf sort_time separates the central glyph from the paper.
            # Replace the original glyph with our fixed two-panel icon.
            glyph = shade == 24 and all(220 < x < 780 and 220 < y < 780 for x,y in points)
            if glyph:
                continue
            pieces.append((points,shade))
    return pieces

# All states use identical outlines and the very same glyph shape IDs.
paper_paths = button_geometry()
glyphs = [movie.shape([(left,308),(left+188,302),(left+192,687),(left+4,693)],
                      (24,23,22,255)) for left in (284,526)]

def button_paths(state):
    pieces=[]
    for points,tone in paper_paths:
        shade=tone
        if state == 'Over':
            shade=round(tone*205/256+51)
        elif state == 'Down':
            shade=round(tone*179/256)
        pieces.append(movie.shape(points,(shade,shade-1,shade-2,255)))
    return pieces + glyphs

marker = movie.shape([(226,710),(493,877),(769,710),(796,780),
                      (505,1030),(204,781)], (15,14,13,255))
for state in ('Up','Over','Down'):
    paths = button_paths(state)
    movie.sprite('PSMode'+state, paths)
    movie.sprite('PSModeSelected'+state, paths+[marker])

dark=(30,27,26,255)
paper=(225,220,211,255)
# Slightly uneven tips and brush edges, in the same 45-unit paper square.
star = [(21,7),(22.4,6.5),(24.7,12),(26.3,16.9),(31,17.1),
        (37.7,16.7),(38,18),(33.1,22.2),(29.4,25.3),(30.1,28),
        (32.6,35.7),(31.5,36.3),(26,32.7),(22.4,30.1),(18,33.2),
        (12.2,37),(11.5,36),(13.4,29.7),(14.6,25.7),(10.7,22.9),
        (6.2,19),(6.6,17.9),(13.8,17.3),(18,17.2),(19.3,12.5)]
star = [(22.5 + (x-22.1)*0.8, 22.5 + (y-21.75)*0.8) for x,y in star]
for name,fill,ink in [('Tab',paper,dark),('Active',dark,paper),('Target',(254,223,131,255),dark)]:
    parts=[movie.shape([(1,1),(44,0),(45,44),(0,45)],dark),
           movie.shape([(3,3),(42,2),(43,42),(2,43)],fill),
           movie.field(45,45,24,ink,dy=3)]
    movie.sprite('PS'+name,parts)
    movie.sprite('PSStar'+name,parts[:2]+[movie.shape(star,ink)])
movie.sprite('PSCount',[movie.shape([(0,0),(150,1),(149,33),(2,34)],paper),movie.field(150,34,23,dark)])
movie.sprite('PSCountFull',[movie.shape([(0,0),(212,1),(211,33),(2,34)],paper),
                            movie.field(212,34,23,(167,19,21,255))])
def warning_rect(x,y,w,h,alpha):
    return movie.shape([(x,y),(x+w,y),(x+w,y+h),(x,y+h)],(208,25,27,alpha))
movie.sprite('PSFull',[warning_rect(0,0,600,600,76),
                       warning_rect(0,0,600,5,224),warning_rect(0,595,600,5,224),
                       warning_rect(0,5,5,590,224),warning_rect(595,5,5,590,224)])

movie.write(OUT / 'swfs/paged_storage.swf')
(OUT / 'swfs/swflist.gon.append').write_text('game [ paged_storage.swf ]\n')
print('Paged Storage symbols:', len(movie.exports))
