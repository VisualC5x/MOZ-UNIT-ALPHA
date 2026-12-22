import json, re, sys

def key(v):
    n = [int(x) for x in re.findall(r'\d+', v)][:4]
    return n + [0] * (4 - len(n))

mod = json.load(open('mod.json'))
if sys.argv[1] == '--write':
    mod['version'] = sys.argv[2]
    json.dump(mod, open('mod.json', 'w'), indent=2)
    log = open('changelog.md', encoding='utf-8').read()
    open('changelog.md', 'w', encoding='utf-8').write(re.sub(r'^# .*', '# ' + sys.argv[2], log, count=1))
else:
    last, own = sys.argv[1], mod['version']
    if not last or key(own) > key(last):
        print(own)
    else:
        print(re.sub(r'(\d+)$', lambda m: str(int(m[1]) + 1), last))
