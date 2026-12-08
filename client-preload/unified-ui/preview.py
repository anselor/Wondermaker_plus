#!/usr/bin/env python3
"""Browser preview of the native touchscreen pages. Local only; no printer.

Builds tests/unified_ui/screen_preview.cpp, which runs the production views
(native/*.hpp) against the fake LVGL in tests/unified_ui/fake_lvgl.hpp with
the fixture status, and writes the widget trees they create as static HTML.
The stock page frames (status bar, sidebar, Settings tabs, panel, XYZ and Home
controls) are minimal stand-ins, drawn dashed; fonts are browser stand-ins
for the stock Myriad Pro bitmaps.

    python3 client-preload/unified-ui/preview.py [--output DIR] [--serve [PORT]]
"""
import argparse
import html
import json
import re
import subprocess
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

UI = Path(__file__).resolve().parent
ROOT = UI.parents[1]
VENDOR = UI.parent/'openace-compat/screen1113/source/vendor'
SOURCE = ROOT/'tests/unified_ui/screen_preview.cpp'
FIXTURE = UI/'fixture.json'
OPENACE_FIXTURE = UI.parent/'openace-compat/screen1113/fixtures/management_structured1080.json'
DEFAULT_OUTPUT = ROOT/'analysis/unified-ui-preview'

# Stock font addresses resolved by screen_preview.cpp: (px size, bold, line height).
FONTS = {
    'MyriadPro_Bold_20': (20, True, 25), 'MyriadPro_Bold_24': (24, True, 29),
    'MyriadPro_Bold_30': (30, True, 36), 'MyriadPro_Regular_16': (16, False, 20),
    'MyriadPro_Regular_20': (20, False, 26), 'MyriadPro_Regular_22': (22, False, 28),
    'MyriadPro_Regular_24': (24, False, 30), 'Montserrat_14': (14, False, 16),
}
# LVGL built-in symbols (FontAwesome private use area) used by the views.
SYMBOLS = {'': '✎', '': '✕', '': '✓', '': '▲',
           '': '▼', '': '◀', '': '▶', '': '↻'}
# Stock card styles the filament page adds (selected head tab has the accent border).
STOCK_STYLES = {'0x463c908': 'background:#4a4b50;border-radius:6px;',
                # btn_style (lvgl_style_init): radius 6, #545559, 1 px white border at opacity 10, shadow 8 at (2,3).
                '0x463c8e8': 'background:#545559;border-radius:6px;border:1px solid rgba(255,255,255,0.04);box-shadow:2px 3px 8px rgba(0,0,0,0.35);',
                '0x463c918': 'background:#4a4b50;border-radius:6px;border:2px solid #cc4815;'}


def build(work):
    """Compile the preview program with the test flags; return its path."""
    work = Path(work)
    work.mkdir(parents=True, exist_ok=True)
    binary = work/'screen_preview'
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Wextra', '-Werror', '-pthread', '-I'+str(UI), '-I'+str(VENDOR),
                    str(SOURCE), '-o', str(binary)], check=True)
    return binary


def capture(binary, fixture=FIXTURE, openace_fixture=OPENACE_FIXTURE):
    """Run the production views and return {'pages': [...], 'scenarios': {...}}."""
    result = subprocess.run([str(binary), str(fixture), str(openace_fixture)],
                            check=True, capture_output=True, text=True, timeout=60)
    return json.loads(result.stdout)


def rgba(value, opacity=255):
    value = int(value)
    return 'rgba(%d,%d,%d,%.3f)' % ((value >> 16) & 255, (value >> 8) & 255, value & 255, opacity/255)


def visible_texts(node, hidden=False):
    """Label texts that are shown, depth first."""
    hidden = hidden or node['hidden']
    out = [node['text']] if node.get('text') and not hidden else []
    for child in node['children']:
        out += visible_texts(child, hidden)
    return out


def node_html(node, offset_x=0, offset_y=0):
    if node['hidden']:
        return ''
    kind = node['kind']
    label = 'text' in node
    style = ['left:%dpx' % (node['x']+offset_x), 'top:%dpx' % (node['y']+offset_y)]
    style.append('width:%dpx' % node['w'] if node['width_fixed'] or not label else 'white-space:pre')
    if node['height_fixed'] or not label:
        style.append('height:%dpx' % node['h'])
    for name in node.get('styles', []):
        style.append(STOCK_STYLES.get(name, ''))
    if 'bg' in node and node['bg_opacity'] > 0 and kind != 'line':
        style.append('background:' + rgba(node['bg'], node['bg_opacity']))
    if node['border_width'] > 0:
        colour = rgba(node['border_color']) if node['border_color'] else '#888'
        style.append('border:%dpx solid %s' % (node['border_width'], colour))
    if node['radius']:
        style.append('border-radius:%s' % ('50%' if node['radius'] >= 1000 else '%dpx' % node['radius']))
    opacity = node['opacity']/255
    if node['disabled'] and not node.get('disabled_bg'):
        opacity *= 0.45  # Stand-in for the stock disabled style.
    if opacity < 1:
        style.append('opacity:%.2f' % opacity)
    if 'font' in node and node['font'] in FONTS:
        size, bold, line = FONTS[node['font']]
        style.append('font-size:%dpx;line-height:%dpx;font-weight:%d' % (size, line, 700 if bold else 400))
    if 'text_color' in node:
        style.append('color:' + rgba(node['text_color']))
    if node.get('text_align'):
        style.append('text-align:' + {1: 'left', 2: 'center', 3: 'right'}.get(node['text_align'], 'left'))
    classes = ['n', kind]
    if node.get('standin'):
        classes.append('standin')
    if node['clickable'] or kind == 'button':
        classes.append('touch')
    if label:
        mode = node.get('long_mode', -1)
        classes.append({1: 'dot', 2: 'clip1', 3: 'clip1', 4: 'clip'}.get(mode, 'wrap'))
    inner = ''
    if label:
        text = node['text']
        for symbol, replacement in SYMBOLS.items():
            text = text.replace(symbol, replacement)
        inner = html.escape(text)
    elif kind == 'image':
        name = node.get('image', '')
        number = re.search(r'number_icon_(\d)_', name)
        if number:
            # Stock circled head number: grey ring and white digit, or both in
            # the recolour when it is set.
            ring, digit = (rgba(node['tint']),)*2 if 'tint' in node else ('#7d7d80', '#fff')
            classes.append('headicon')
            style.append('border:2px solid %s;border-radius:50%%;color:%s' % (ring, digit))
            inner = number.group(1)
        elif 'tint' in node or 'filament' in name:
            classes.append('swatch')
            if 'tint' in node:
                style.append('background:' + rgba(node['tint']))
        else:
            classes.append('placeholder')
        if not number:
            inner = '<span class="img-name">%s</span>' % html.escape(name.split(':')[-1])
    elif kind == 'line' and node.get('points'):
        colour = rgba(node['border_color']) if node['border_color'] else '#888'
        points = ' '.join('%d,%d' % (x, y) for x, y in node['points'])
        inner = ('<svg width="%d" height="%d"><polyline points="%s" fill="none" stroke="%s" stroke-width="2"/></svg>'
                 % (node['w'], node['h'], points, colour))
    pad_x, pad_y = node['inset_x']//2, node['inset_y']//2
    children = ''.join(node_html(child, pad_x, pad_y-node['scroll']) for child in node['children'])
    title = ' title="%s"' % html.escape(node.get('image', '')) if kind == 'image' else ''
    return '<div class="%s" style="%s"%s>%s%s</div>' % (' '.join(classes), ';'.join(s for s in style if s), title, inner, children)


CSS = '''
:root{color-scheme:dark}
body{margin:0;padding:16px;background:#151618;color:#ddd;font:14px system-ui,sans-serif}
h1{font-size:20px;margin:0 0 4px}h2{font-size:16px;margin:24px 0 8px}
.intro{max-width:820px;color:#aaa;line-height:1.4}
.controls{margin:12px 0;display:flex;gap:16px;flex-wrap:wrap}
.pages{display:flex;flex-wrap:wrap;gap:24px}
figure{margin:0}figcaption{margin:6px 0 0;max-width:800px;color:#aaa;font-size:12px}
figcaption b{color:#eee;font-size:14px}
.screen{position:relative;width:800px;height:480px;overflow:hidden;background:#000;color:#eee;
 font-family:"Myriad Pro","Source Sans 3","Source Sans Pro","Segoe UI",Roboto,sans-serif;font-size:20px;line-height:26px}
.layer{position:absolute;inset:0}
.n{position:absolute;box-sizing:border-box;overflow:hidden}
.label{overflow:visible}.label.wrap{white-space:pre-wrap;overflow-wrap:anywhere}
.label.clip,.label.dot,.label.clip1{overflow:hidden}.label.dot,.label.clip1{white-space:pre;text-overflow:ellipsis}
.swatch{border-radius:50%;background:radial-gradient(circle at 35% 35%,#fff,#bbb)}
.placeholder{outline:1px dashed #777}
.headicon{text-align:center;font-size:20px;line-height:31px}.img-name{display:none}
.placeholder .img-name{display:block;font-size:10px;line-height:12px;color:#999;padding:2px}
body.show-touch .touch{outline:1px dashed rgba(0,200,255,.7)}
body.show-standin .standin{outline:1px dashed rgba(255,200,0,.45)}
body.fade-standin .standin{filter:grayscale(1) brightness(.75)}
'''

SCRIPT = '''
for (const box of document.querySelectorAll('.controls input')) {
  const apply = () => document.body.classList.toggle(box.value, box.checked);
  box.addEventListener('change', apply); apply();
}
'''


def render(data):
    groups = {}
    for page in data['pages']:
        groups.setdefault(page['scenario'], []).append(page)
    sections = []
    for scenario, pages in groups.items():
        figures = []
        for page in pages:
            layers = ''.join('<div class="layer">%s</div>' % node_html(layer) for layer in page['layers'])
            figures.append('<figure id="%s"><div class="screen" data-page="%s">%s</div>'
                           '<figcaption><b>%s</b> &middot; %s<br>%s</figcaption></figure>'
                           % (page['id'], page['id'], layers, html.escape(page['title']), page['id'], html.escape(page['note'])))
        sections.append('<h2>Scenario: %s</h2><div class="pages">%s</div>' % (html.escape(scenario), ''.join(figures)))
    return ('<!doctype html><html lang="en"><head><meta charset="utf-8"><title>WM+ screen preview</title>'
            '<style>%s</style></head><body>'
            '<h1>WM+ touchscreen preview</h1><p class="intro">Widget trees created by the production views '
            '(client-preload/unified-ui/native) against the fake LVGL, from fixture.json and the screen1113 '
            'openACE fixture projected by native::project(). Stock page frames are stand-ins (dashed yellow); '
            'the vendor draws them on the printer. Fonts and stock images are browser stand-ins.</p>'
            '<div class="controls"><label><input type="checkbox" value="show-standin" checked> Outline stock stand-ins</label>'
            '<label><input type="checkbox" value="fade-standin"> Grey out stock stand-ins</label>'
            '<label><input type="checkbox" value="show-touch"> Outline touch targets</label></div>'
            '%s<script>%s</script></body></html>' % (CSS, ''.join(sections), SCRIPT))


def write(output, binary):
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    data = capture(binary)
    (output/'pages.json').write_text(json.dumps(data, indent=1))
    (output/'index.html').write_text(render(data))
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument('--serve', type=int, nargs='?', const=8767, metavar='PORT')
    args = parser.parse_args()
    data = write(args.output, build(args.output/'build'))
    print('%d pages: %s' % (len(data['pages']), args.output/'index.html'))
    if args.serve:
        server = ThreadingHTTPServer(('127.0.0.1', args.serve), partial(SimpleHTTPRequestHandler, directory=str(args.output)))
        print('http://127.0.0.1:%d/' % args.serve, flush=True)
        server.serve_forever()


if __name__ == '__main__':
    main()
