"""Bake a tileable windshield water height/normal sequence. Distances are in millimetres."""
from pathlib import Path
import math
import cv2
import numpy as np
from PIL import Image

WIDTH = 320
RES = 512
FPS = 16
rng = np.random.default_rng(2757)
film = np.zeros((RES, RES), np.float32)
drops = []
events = dict(impacts=0, merges=0, releases=0)
scale = RES / WIDTH


class Drop:
    def __init__(self):
        self.x, self.y = rng.uniform(0, WIDTH, 2)
        self.r = rng.uniform(.85, 2.5) if rng.random() < .92 else rng.uniform(2.6, 3.7)
        self.pin = rng.uniform(2.2, 3.5)
        self.age = self.speed = 0.
        self.phase = rng.uniform(0, 6.28)
        self.moving = False


def advance(dt):
    film[:] *= math.exp(-dt / 0.82)
    for _ in range(rng.poisson(31 * dt)):
        drops.append(Drop())
        events['impacts'] += 1
    occupied = {}
    for d in sorted(drops, key=lambda a: -a.r):
        d.age += dt
        old = (d.x, d.y)
        wet = film[int(d.y * scale) % RES, int(d.x * scale) % RES]
        if d.age > .13 and d.r > d.pin * (1 - .22 * wet):
            if not d.moving:
                events['releases'] += 1
            d.moving = True
        if d.moving:
            target = min(74., max(4., (d.r - 1.45) * 20 + wet * 9))
            d.speed += (target - d.speed) * min(1., dt * 2.)
            d.y += dt * d.speed
            d.x += dt * d.speed * (.12 * math.sin(.075 * d.y + d.phase) + .05 * math.sin(.21 * d.y))
            # Water left on the pane costs volume and can arrest a small runner.
            d.r -= dt * d.speed * .007
            if d.r < 1.65:
                d.moving = False
                d.speed = 0.
            if d.y < WIDTH and 0 <= d.x < WIDTH:
                cv2.line(film, tuple(round(v*scale) for v in old), (round(d.x*scale), round(d.y*scale)),
                         .55, max(1, round(d.r * scale * .52)))
        else:
            d.r -= dt * .085
        d.x %= WIDTH
        d.y %= WIDTH
        if d.r < .64:
            continue
        cell = (int(d.x//10), int(d.y//10))
        merged = False
        for dx in (-1,0,1):
            for dy in (-1,0,1):
                for other in occupied.get(((cell[0]+dx)%32,(cell[1]+dy)%32), []):
                    vx = (d.x - other.x + WIDTH/2) % WIDTH - WIDTH/2
                    vy = (d.y - other.y + WIDTH/2) % WIDTH - WIDTH/2
                    if vx*vx + vy*vy < (.85*(d.r+other.r))**2:
                        volume = other.r**3 + d.r**3
                        fraction = d.r**3 / volume
                        other.x = (other.x + vx*fraction) % WIDTH
                        other.y = (other.y + vy*fraction) % WIDTH
                        other.r = volume**(1/3)
                        events['merges'] += 1
                        merged = True
                        break
                if merged: break
            if merged: break
        if not merged:
            occupied.setdefault(cell, []).append(d)
    drops[:] = [d for bucket in occupied.values() for d in bucket]


def snapshot():
    # Draw into a periodic height field so downhill tracks cross the image seam.
    h = .14 * cv2.GaussianBlur(film, (5,5), 1.)
    for d in drops:
        spread = 1 + .65 * math.exp(-d.age*12) * math.sin(min(d.age/.14,1)*math.pi)
        rx = d.r * scale * spread
        ry = rx * (1 + .30*d.speed/55)
        cx,cy = d.x*scale,d.y*scale
        ix = np.arange(math.floor(cx-rx),math.ceil(cx+rx)+1)
        iy = np.arange(math.floor(cy-ry),math.ceil(cy+ry)+1)
        rr = ((ix-cx)/rx)[None,:]**2 + ((iy-cy)/ry)[:,None]**2
        z = np.maximum(0,1-rr)**.76 * d.r/spread**2
        region = np.ix_(iy%RES,ix%RES)
        h[region] = np.maximum(h[region],z)
    return h


def encode(h):
    sx,sy = [(np.roll(h,1,axis)-np.roll(h,-1,axis))*scale*.5 for axis in (1,0)]
    norm = np.sqrt(1+sx*sx+sy*sy)
    return (255*np.stack((.5+.5*sx/norm,.5+.5*sy/norm,np.clip(h*2.7,0,1)),axis=2)).round().astype('uint8')


if __name__ == '__main__':
    for _ in range(8*FPS*2):
        advance(1/(2*FPS))
    # Overlap a short continuation with the beginning for a continuous four-second loop.
    frames=[]
    for _ in range(72):
        for _ in range(2):
            advance(1/(2*FPS))
        frames.append(snapshot())
    atlas=np.empty((8*RES,8*RES,3),np.uint8)
    for i in range(64):
        h=frames[i]
        if i<8:
            a=i/8
            a=a*a*(3-2*a)
            h=frames[64+i]*(1-a)+h*a
        x,y=i%8*RES,i//8*RES
        atlas[y:y+RES,x:x+RES]=encode(h)
    dest=Path(__file__).resolve().parents[1]/'Saved/WindshieldWater'
    dest.mkdir(exist_ok=True)
    Image.fromarray(atlas).save(dest/'T_WindshieldWater.png')
    print(events)
