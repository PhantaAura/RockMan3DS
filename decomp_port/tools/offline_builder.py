"""Build the standalone installer from the web assets, with no disc data."""
import base64
import json
from pathlib import Path
import re
import sys

web = Path(__file__).resolve().parents[2] / 'docs'
page = (web / 'index.html').read_text().split('    <!-- STEP 02:')[0]
page = re.sub(r'  <link [^>]+>\n', '', page)
css = re.sub(r'@import [^\n]+', '', (web / 'style.css').read_text())
page = page.replace('</head>', '<style>' + css + '</style></head>')
page = page.replace('IN-BROWSER EXTRACTOR + FBI QR', 'OFFLINE LANGUAGE PACK BUILDER')
page = page.replace('<details class="language-pack">', '<details class="language-pack" open>')
template = base64.b64encode((web / 'languages/template.tsv').read_bytes()).decode()
page = page.replace('href="languages/template.tsv" download',
                    'href="data:text/plain;base64,' + template + '" download="template.tsv"')
labels = {p.stem: p.read_text() for p in (web / 'languages').glob('*.tsv') if p.stem != 'template'}
page += '</div><script>globalThis.localLabels=' + json.dumps(labels).replace('<', r'\u003c') + ';</script>\n'
for js in ['fzstd', 'chd', 'app', 'xdelta', 'language']:
    script = (web / (js + '.js')).read_text()
    assert '</script' not in script.lower()
    page += '<script>\n' + script + '\n</script>\n'
Path(sys.argv[1]).write_text(page + '</body></html>\n')
