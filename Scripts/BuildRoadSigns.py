"""Render the project's Chinese road signs to a shared texture atlas."""
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


size = 512
image = Image.new('RGB', (size * 4, size * 4), '#26323b')
draw = ImageDraw.Draw(image)
font_path = Path('C:/Windows/Fonts/msyh.ttc')


def text(index, x, y, value, points, color='white'):
    origin = ((index % 4) * size, (index // 4) * size)
    draw.text((origin[0] + x, origin[1] + y), value, fill=color,
              font=ImageFont.truetype(str(font_path), points), anchor='mm')


def rect(index, color, border='white'):
    x, y = (index % 4) * size, (index // 4) * size
    draw.rounded_rectangle((x+11,y+11,x+501,y+501), radius=21, fill=color, outline=border, width=11)


for i, speed in enumerate((70, 60, 50, 40)):
    rect(i, '#e9edf2', '#b2bfd1')
    x, y = i * size, 0
    draw.ellipse((x+45,y+45,x+467,y+467), fill='#f9fbfd', outline='#c6242b', width=35)
    text(i, 256, 244, str(speed), 202, '#151a21')

rect(4, '#f1bb36', '#202526')
text(4, 256, 137, '前方弯道', 83, '#1a2023')
curve_x, curve_y = 0, size
draw.line([(curve_x + 204, curve_y + 397), (curve_x + 204, curve_y + 338),
           (curve_x + 218, curve_y + 309), (curve_x + 248, curve_y + 293),
           (curve_x + 316, curve_y + 293)], fill='#1a2023', width=28, joint='curve')
draw.polygon([(curve_x + 304, curve_y + 250), (curve_x + 357, curve_y + 293),
              (curve_x + 304, curve_y + 336)], fill='#1a2023')
rect(5, '#f1bb36', '#202526')
text(5, 256, 137, '前方坡道', 83, '#1a2023')
text(5, 256, 339, '↗', 164, '#1a2023')

for index, lines, bg in (
    (6, ('前方隧道', '100 米'), '#14548b'),
    (7, ('开启近光灯', '保持车距'), '#14548b'),
    (8, ('隧道出口', '注意车速'), '#14548b'),
    (9, ('试驾终点', '500 米'), '#166250'),
    (10, ('试驾终点', '100 米'), '#166250'),
    (11, ('终点停车区', '靠右慢行  ›'), '#166250'),
    (12, ('试驾公路', '全长 5 公里'), '#14548b'),
    (13, ('紧急出口', '↑'), '#186c54'),
    (14, ('隧  道', '保持车道'), '#14548b'),
    (15, ('路口减速', '注意横穿'), '#f1bb36'),
):
    rect(index, bg, '#202526' if index == 15 else 'white')
    color = '#202526' if index == 15 else 'white'
    text(index, 256, 175, lines[0], 80 if len(lines[0]) <= 4 else 66, color)
    text(index, 256, 324, lines[1], 73 if len(lines[1]) <= 4 else 62, color)

image.save(sys.argv[1])
