import json, sys, zipfile, pathlib
version = json.load(open('mod.json'))['version']
for gd in ('2.2081', '2.2091'):
    parts = sorted(pathlib.Path('parts').glob(f'gd-{gd}-*/*.geode'))
    if len(parts) != 2:
        sys.exit(f'expected 2 packages for {gd}, got {len(parts)}')
    out = f'LNTB017.MOZ-Unit-Alpha.{version}.GD{gd}.geode'
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
        seen = set()
        for part in parts:
            with zipfile.ZipFile(part) as src:
                for name in src.namelist():
                    if name not in seen:
                        seen.add(name)
                        z.writestr(name, src.read(name))
    print(out, [n for n in seen if n.endswith(('.dll', '.so'))])
