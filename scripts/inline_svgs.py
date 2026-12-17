"""Refresh the illustrations inlined in page/index.html from the C++ engine's SVG output.

    python scripts/inline_svgs.py cpp/out page/index.html

Each <svg data-ill="boy|skate|girl"> in the page is replaced with the matching
<name>.svg. The boy hangs from the heading's dot, so his SVG is aria-hidden
(the heading already reads "play dot"); the other two keep their alt text.
"""
import re
import sys

svg_dir, page = sys.argv[1], sys.argv[2]
html = open(page, encoding='utf-8').read()

for name in ('boy', 'skate', 'girl'):
    s = open(f'{svg_dir}/{name}.svg', encoding='utf-8').read().strip()
    s = s.replace('<svg xmlns="http://www.w3.org/2000/svg" ',
                  '<svg xmlns="http://www.w3.org/2000/svg" style="display: block; width: 100%; height: auto; overflow: visible" ', 1)
    if name == 'boy':
        s = re.sub(r'role="img" aria-label="[^"]*"', 'aria-hidden="true"', s, count=1)
    html, n = re.subn(r'<svg xmlns="http://www.w3.org/2000/svg"[^>]*data-ill="%s".*?</svg>' % name,
                      lambda m: s, html, count=1, flags=re.S)
    if n != 1:
        sys.exit(f'{name}: no <svg data-ill="{name}"> in {page}')

open(page, 'w', encoding='utf-8').write(html)
print('updated', page)
