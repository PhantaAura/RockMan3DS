"""Bundle the installer, labels and gallery into one offline HTML file."""
import base64
import json
from pathlib import Path
import re
import sys

web = Path(__file__).resolve().parents[2] / 'docs'


def uri(name, mime='image/png'):
    return f'data:{mime};base64,' + base64.b64encode((web / name).read_bytes()).decode()


def embed(match):
    code = (web / match[1]).read_text()
    assert '</script' not in code.lower()
    return '<script>\n' + code + '\n</script>'


page = (web / 'index.html').read_text()
page = re.sub(r'  <link [^>]+>\n', '', page)
css = (web / 'style.css').read_text()
page = page.replace('</head>', '<style>' + css + '</style></head>')
page = page.replace('href="languages/template.tsv" download',
                    'href="' + uri('languages/template.tsv', 'text/plain') + '" download="template.tsv"')
labels = {p.stem: p.read_text() for p in (web / 'languages').glob('*.tsv') if p.stem != 'template'}
frames = {k: uri('frame_' + k + '.png') for k in re.findall(
    r'"([a-z]?\d{4})"', (web / 'gallery.js').read_text())}
data = 'globalThis.localLabels=' + json.dumps(labels) + ';globalThis.localFrames=' + json.dumps(frames)
page = page.replace('</head>', '<script>' + data.replace('<', r'\u003c') + '</script></head>')
page = re.sub(r'src="([^"]+\.png)"', lambda m: 'src="' + uri(m[1]) + '"', page)
page = re.sub(r'<script src="([^"?]+)(?:\?[^"]*)?"></script>', embed, page)
Path(sys.argv[1]).write_text(page)
