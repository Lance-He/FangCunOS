"""PicoLink 图标：像素墨水屏风格（UI 规范 §1 的调色板），32×32 像素格放大到 1024。

用法：python tools/make_icon.py src-tauri/icons/source.png
然后：npx tauri icon src-tauri/icons/source.png
"""
import sys

from PIL import Image

INK, INK2, INK3 = (0x1B, 0x1B, 0x1B, 255), (0x5C, 0x5A, 0x55, 255), (0xA9, 0xA5, 0x9C, 255)
PAPER, BODY, CLEAR = (0xEE, 0xEB, 0xE3, 255), (0xF7, 0xF6, 0xF2, 255), (0, 0, 0, 0)

G = 32
im = Image.new("RGBA", (G, G), CLEAR)
px = im.load()


def rect(x0, y0, x1, y1, c):
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            px[x, y] = c


def stepped(x0, y0, x1, y1, c):
    """实心矩形，四角各缺 1 格（阶梯角）。"""
    rect(x0, y0, x1, y1, c)
    for x, y in ((x0, y0), (x1, y0), (x0, y1), (x1, y1)):
        px[x, y] = CLEAR


# 硬阴影（右下偏 2 格），机身描边，机身
stepped(8, 4, 26, 31, INK)
stepped(6, 2, 24, 29, INK)
px[25, 30] = INK  # 机身右下缺角处补上阴影
rect(7, 3, 23, 28, BODY)
for x, y in ((7, 3), (23, 3), (7, 28), (23, 28)):
    px[x, y] = INK
# 屏幕：墨线框 + 纸色
rect(9, 5, 21, 25, INK)
rect(10, 6, 20, 24, PAPER)
# 屏幕内容：状态栏、标题、几行字、抖点块
rect(10, 8, 20, 8, INK3)
rect(11, 10, 16, 11, INK)
for i, w in enumerate((8, 6, 8, 5)):
    rect(11, 13 + i * 2, 11 + w, 13 + i * 2, INK2)
for y in range(21, 24):
    for x in range(11, 20):
        if (x + y) % 2 == 0:
            px[x, y] = INK
# 机身下巴上的指示点
rect(15, 27, 15, 27, INK)

im.resize((1024, 1024), Image.NEAREST).save(sys.argv[1])
