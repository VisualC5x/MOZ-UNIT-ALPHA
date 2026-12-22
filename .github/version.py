import json, re, sys

def key(v):
    n = [int(x) for x in re.findall(r'\d+', v)][:4]
    return n + [0] * (4 - len(n))

mod = json.load(open('mod.json'))
if sys.argv[1] == '--write':
    mod['version'] = sys.argv[2]
    json.dump(mod, open('mod.json', 'w'), indent=2)
    log = open('changelog.md', encoding='utf-8').read()
    title = '# ' + sys.argv[2]
    if log.startswith('# Next'):
        log = log.replace('# Next', title, 1)
    elif not log.startswith(title + '\n'):
        log = title + '\n- Small fixes under the hood.\n\n' + log
    open('changelog.md', 'w', encoding='utf-8').write(log)
else:
    last, own = sys.argv[1], mod['version']
    if not last or key(own) > key(last):
        print(own)
    else:
        print(re.sub(r'(\d+)$', lambda m: str(int(m[1]) + 1), last))
