"""Turn the boy's SVG from the C++ engine into the data the three.js scene builds from.

    python scripts/svg_to_3d.py cpp/out/boy.svg 3d/index.html

Reads each ink stroke's centre line (<path class="pd-pen">, with its width) and each
colour fill (<path class="pd-fill">), then rewrites the `const data = {...};` line in
the page. The scene turns pens into wire tubes and fills into card slabs.
"""
import json
import re
import sys

svg_path, page = sys.argv[1], sys.argv[2]
s = open(svg_path, encoding='utf-8').read()

vb = [float(v) for v in re.search(r'viewBox="([^"]+)"', s).group(1).split()]


def pts(d):
    return [[float(a), float(b)] for a, b in re.findall(r'[ML]\s*(-?[\d.]+)\s+(-?[\d.]+)', d)]


pens = [{'p': pts(m.group(1)), 'w': float(m.group(2))}
        for m in re.finditer(r'<path class="pd-pen" d="([^"]+)"[^>]*stroke-width="([\d.]+)"', s)]
fills = [{'p': pts(m.group(1)), 'c': m.group(2)}
         for m in re.finditer(r'<path class="pd-fill" d="([^"]+)" fill="(#[0-9A-F]{6})"', s)]

data = json.dumps({'vb': vb, 'pens': pens, 'fills': fills}, separators=(',', ':'))
html = open(page, encoding='utf-8').read()
html, n = re.subn(r'^  const data = .*;$', lambda m: '  const data = ' + data + ';', html, count=1, flags=re.M)
if n != 1:
    sys.exit(f'no "  const data = ...;" line in {page}')
open(page, 'w', encoding='utf-8').write(html)
print(f'{len(pens)} pens, {len(fills)} fills -> {page}')
