# From pack/basic to C: python -X utf8 make/pack.py
# names.json + text.XX.json -> gen/text.h (every word the telephone shows), dims.json -> gen/dims.h (every measure).
import json, os
HERE = os.path.dirname(os.path.abspath(__file__)); IN, GEN = HERE + '/../pack/basic/', HERE + '/../gen/'
LANGUAGES = ('ko', 'en')
def read(n): return json.load(open(IN + n, encoding='utf8'))
def c(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'
def main():
    names, text = read('names.json'), {k: read(f'text.{k}.json') for k in LANGUAGES}
    for k in LANGUAGES:
        text[k]['plane'] = names['plane'][k]; text[k]['service'] = names['service']; assert text[k].keys() == text['ko'].keys(), set(text[k]) ^ set(text['ko'])
        for w in ('note4', 'none2', 'rest'): text[k][w] = text[k][w].replace('{0}', names['service'])
    keys, flat = [], {k: [] for k in LANGUAGES}
    for w, v in text['ko'].items():
        if isinstance(v, list): keys.append((f'W_{w.upper()}', len(v))); [flat[k].extend(text[k][w]) for k in LANGUAGES]; assert all(len(text[k][w]) == len(v) for k in LANGUAGES)
        else: keys.append((f'W_{w.upper()}', 1)); [flat[k].append(text[k][w]) for k in LANGUAGES]
    out, n = ['// Made by make/pack.py from pack/basic. Do not edit.', '#ifndef POCKET_TEXT_H', '#define POCKET_TEXT_H', 'enum {'], 0
    for w, size in keys: out.append(f'    {w} = {n},'); n += size
    out += [f'    W_ALL = {n}', '};', f'static const char *const pocket_text[{len(LANGUAGES)}][W_ALL] = {{']
    for k in LANGUAGES: out += ['    {', *['        ' + ', '.join(c(s) for s in flat[k][i:i + 6]) + ',' for i in range(0, n, 6)], '    },']
    open(GEN + 'text.h', 'w', encoding='utf8', newline='\n').write('\n'.join(out + ['};', '#endif']) + '\n')
    out = ['// Made by make/pack.py from pack/basic/dims.json, in centimetres and degrees. Do not edit.', '#ifndef POCKET_DIMS_H', '#define POCKET_DIMS_H']
    for part, m in read('dims.json').items():
        if not isinstance(m, dict): continue
        for k, v in m.items():
            if isinstance(v, (int, float)): out.append(f'#define DIM_{part.upper()}_{k.upper()} {float(v)!r}f')
    open(GEN + 'dims.h', 'w', encoding='utf8', newline='\n').write('\n'.join(out + ['#endif']) + '\n'); print(n, 'texts in', len(LANGUAGES), 'languages')
if __name__ == '__main__': main()
