"""PROTOTYPE. Takes the JSON out of a page that a headless browser wrote: unpack.py page.html data/town.json"""
import html, json, re, sys
text = html.unescape(re.search(r'<pre id="?o"?>(.*?)</pre>', open(sys.argv[1], encoding='utf-8', errors='replace').read(), re.S).group(1))
if text.startswith('ERR'): sys.exit(text)
d = json.loads(text); open(sys.argv[2], 'w', newline='\n').write(json.dumps(d, separators=(',', ':')) + '\n'); print(d['name'], len(d['buildings']), 'buildings')
