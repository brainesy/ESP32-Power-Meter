"""Make an LVGL 9 font .c file (4 bpp, plain) from a TTF with Pillow.
The TTF is managed_components/lvgl__lvgl/scripts/generators/built_in_font/Montserrat-Medium.ttf.
usage: mkfont.py TTF SIZE NAME CHARS OUT  (CHARS: literal characters, or A-B hex range like 0x20-0x7e)"""
import sys
from PIL import Image, ImageDraw, ImageFont

ttf, size, name, chars, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4], sys.argv[5]
if chars.startswith('0x') and '-' in chars[2:]:
    a, b = chars.split('-', 1)
    cps = list(range(int(a, 16), int(b, 16) + 1))
else:
    cps = sorted(set(ord(c) for c in chars))
font = ImageFont.truetype(ttf, size)
asc, desc = font.getmetrics()
PAD = size
glyphs = []
bitmap = bytearray()
top_max, bot_min = 0, 0
for cp in cps:
    ch = chr(cp)
    img = Image.new('L', (size * 3, size * 3), 0)
    ImageDraw.Draw(img).text((PAD, PAD * 2), ch, font=font, fill=255, anchor='ls')
    box = img.getbbox()
    adv = round(font.getlength(ch) * 16)
    if box is None:
        glyphs.append((cp, len(bitmap), adv, 0, 0, 0, 0))
        continue
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    ofs_x, ofs_y = x0 - PAD, PAD * 2 - y1
    px = list(img.crop(box).tobytes())
    nib = [(p + 8) // 17 for p in px]
    start = len(bitmap)
    if len(nib) % 2: nib.append(0)
    for i in range(0, len(nib), 2): bitmap.append((nib[i] << 4) | nib[i + 1])
    glyphs.append((cp, start, adv, w, h, ofs_x, ofs_y))
    top_max = max(top_max, ofs_y + h); bot_min = min(bot_min, ofs_y)

# cmaps: runs of consecutive code points
runs = []
for i, cp in enumerate(cps):
    if runs and cp == runs[-1][0] + runs[-1][1]: runs[-1][1] += 1
    else: runs.append([cp, 1, i + 1])
line_height = round(52 * size / 48)  # same proportions as LVGL's built-in Montserrat
base_line = round(9 * size / 48)
L = []
L.append('// %s: Montserrat Medium %d px, 4 bpp. Generated from the TTF bundled with LVGL\n// (SIL Open Font License); see NOTICE.md.' % (name, size))
L.append('#include "lvgl.h"\n')
L.append('static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {')
for i in range(0, len(bitmap), 16):
    L.append('    ' + ' '.join('0x%02x,' % b for b in bitmap[i:i + 16]))
L.append('};\n')
L.append('static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {')
L.append('    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,')
for cp, start, adv, w, h, ox, oy in glyphs:
    L.append('    {.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, .ofs_x = %d, .ofs_y = %d}, /* U+%04X */' % (start, adv, w, h, ox, oy, cp))
L.append('};\n')
L.append('static const lv_font_fmt_txt_cmap_t cmaps[] = {')
for start, length, gid in runs:
    L.append('    {.range_start = %d, .range_length = %d, .glyph_id_start = %d, .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},' % (start, length, gid))
L.append('};\n')
L.append('''static const lv_font_fmt_txt_dsc_t font_dsc = {
    .glyph_bitmap = glyph_bitmap,
    .glyph_dsc = glyph_dsc,
    .cmaps = cmaps,
    .kern_dsc = NULL,
    .kern_scale = 0,
    .cmap_num = %d,
    .bpp = 4,
    .kern_classes = 0,
    .bitmap_format = 0,
};

const lv_font_t %s = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = %d,
    .base_line = %d,
    .subpx = LV_FONT_SUBPX_NONE,
    .underline_position = %d,
    .underline_thickness = %d,
    .dsc = &font_dsc,
    .fallback = NULL,
    .user_data = NULL,
};''' % (len(runs), name, line_height, base_line, -round(size * 0.075), max(1, round(size * 0.05))))
open(out, 'w').write('\n'.join(L) + '\n')
print(name, 'glyphs', len(glyphs), 'bytes', len(bitmap), 'line_height', line_height, 'base_line', base_line, 'top', top_max, 'bottom', bot_min)
for g in glyphs:
    if chr(g[0]) in '1-!g': print(chr(g[0]), g)
