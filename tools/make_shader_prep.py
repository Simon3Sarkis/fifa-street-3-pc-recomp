"""Generate src/fifastreet3_shader_prep.inc: what the game needs to build its shaders at first start.

The port keeps a shader cache (userdata/cache/shaders/shareable: 4541083B.xsh = guest shaders,
4541083B.<fbo|fsi>.vk.xpso = pipeline descriptions). A new player starts with an empty one, so every
shader and pipeline is built the first time a scene shows it (held-back or slow frames). This tool
reads the caches of test runs and writes a recipe the game follows at first start:

- each shader: where its microcode is in the player's own game files (archive, entry, offset, size)
  plus the few words the game rewrites at run time (vertex fetch instructions, set from each
  model's vertex layout), and the hash the rebuilt microcode must have;
- each pipeline description whose shaders can all be rebuilt (render states and shader hashes).

No game files or microcode go into the output: the game reads them from the player's copy and
checks each rebuilt shader against its hash. Shaders the game makes itself while running (not in
any file) are left out and still build when first used.

Usage: python tools/make_shader_prep.py <game folder> <cache folder or .xsh/.xpso file>...
Every 4541083B.xsh / 4541083B.*.vk.xpso under the given folders is merged.
"""
import glob
import os
import struct
import sys

import numpy as np

ARCHIVES = ['data/shaders/shaders.big', 'data/lynx/lynxshaders.big']
PIPELINE_RECORD = 68  # PipelineStoredDescription: description hash (8) + PipelineDescription (60)
MAX_PATCHED_FRACTION = 0.25  # more rewritten words than this: not the same shader


def refpack(d):
    """EA RefPack (0x10FB) decompression."""
    flags = d[0]
    assert d[1] == 0xFB
    p = 2
    size_len = 4 if flags & 0x80 else 3
    if flags & 0x01:
        p += size_len
    size = int.from_bytes(d[p:p + size_len], 'big')
    p += size_len
    out = bytearray()
    while p < len(d):
        b0 = d[p]
        if b0 < 0x80:
            b1 = d[p + 1]
            p += 2
            lit, cnt, off = b0 & 3, ((b0 & 0x1C) >> 2) + 3, ((b0 & 0x60) << 3) + b1 + 1
        elif b0 < 0xC0:
            b1, b2 = d[p + 1], d[p + 2]
            p += 3
            lit, cnt, off = b1 >> 6, (b0 & 0x3F) + 4, ((b1 & 0x3F) << 8) + b2 + 1
        elif b0 < 0xE0:
            b1, b2, b3 = d[p + 1], d[p + 2], d[p + 3]
            p += 4
            lit = b0 & 3
            cnt = ((b0 & 0x0C) << 6) + b3 + 5
            off = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1
        elif b0 < 0xFC:
            lit = ((b0 & 0x1F) << 2) + 4
            p += 1
            out += d[p:p + lit]
            p += lit
            continue
        else:
            lit = b0 & 3
            p += 1
            out += d[p:p + lit]
            p += lit
            break
        out += d[p:p + lit]
        p += lit
        s = len(out) - off
        for i in range(cnt):
            out.append(out[s + i])
    return bytes(out[:size])


def read_big(path):
    big = open(path, 'rb').read()
    assert big[:4] in (b'BIG4', b'BIGF'), path
    n = struct.unpack('>I', big[8:12])[0]
    p = 16
    entries = {}
    for _ in range(n):
        off, size = struct.unpack('>II', big[p:p + 8])
        p += 8
        e = big.index(b'\0', p)
        name = big[p:e].decode('latin1')
        p = e + 1
        d = big[off:off + size]
        entries[name] = refpack(d) if len(d) > 2 and d[1] == 0xFB else d
    return entries


def xxh3(data):
    import xxhash
    return xxhash.xxh3_64_intdigest(data)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    game = sys.argv[1]
    xsh_files, xpso_files = [], []
    for src in sys.argv[2:]:
        if os.path.isfile(src):
            (xsh_files if src.endswith('.xsh') else xpso_files).append(src)
            continue
        xsh_files += glob.glob(os.path.join(src, '**', '4541083B.xsh'), recursive=True)
        xpso_files += glob.glob(os.path.join(src, '**', '4541083B.*.vk.xpso'), recursive=True)

    shaders = {}  # hash -> (type, ucode bytes)
    xsh_header = None
    for path in xsh_files:
        d = open(path, 'rb').read()
        if d[:4] != b'XESH':
            continue
        if xsh_header is None:
            xsh_header = d[:8]
        elif d[:8] != xsh_header:
            print(f'skipped {path}: other shader storage version')
            continue
        q = 8
        while q + 12 <= len(d):
            h, w = struct.unpack('<QI', d[q:q + 12])
            n = w & 0x7FFFFFFF
            if q + 12 + n * 4 > len(d):
                break
            shaders[h] = (w >> 31, d[q + 12:q + 12 + n * 4])
            q += 12 + n * 4

    pipelines = {'fbo': {}, 'fsi': {}}
    xpso_headers = {}
    for path in xpso_files:
        kind = 'fsi' if '.fsi.' in os.path.basename(path) else 'fbo'
        d = open(path, 'rb').read()
        if d[:4] != b'XEPS':
            continue
        header = xpso_headers.setdefault(kind, d[:12])
        if d[:12] != header:
            print(f'skipped {path}: other pipeline storage version')
            continue
        for i in range(12, len(d) - PIPELINE_RECORD + 1, PIPELINE_RECORD):
            record = d[i:i + PIPELINE_RECORD]
            pipelines[kind][record[:8]] = record

    blobs = {}  # (archive index, entry name) -> big-endian words
    for ai, rel in enumerate(ARCHIVES):
        for name, data in read_big(os.path.join(game, rel)).items():
            if name.endswith(('.vso', '.pso')):
                blobs[(ai, name)] = np.frombuffer(data[:len(data) // 4 * 4], dtype='>u4')

    recipes = {}  # hash -> (type, archive, entry, word offset, count, patches)
    for h, (t, ucode) in sorted(shaders.items()):
        want = np.frombuffer(ucode, dtype='>u4')
        n = len(want)
        ext = '.vso' if t == 0 else '.pso'
        best = None
        for key, words in blobs.items():
            if not key[1].endswith(ext) or len(words) < n:
                continue
            for o in range(len(words) - n + 1):
                same = int((words[o:o + n] == want).sum())
                if best is None or same > best[0]:
                    best = (same, key, o)
        if best is None:
            continue
        same, key, o = best
        diff = np.nonzero(blobs[key][o:o + n] != want)[0]
        if len(diff) > MAX_PATCHED_FRACTION * n:
            continue
        rebuilt = blobs[key][o:o + n].copy()
        patches = [(int(i), int(want[i])) for i in diff]
        for i, v in patches:
            rebuilt[i] = v
        assert xxh3(rebuilt.astype('>u4').tobytes()) == h
        recipes[h] = (t, key[0], key[1], o, n, patches)

    out_pipelines = {}
    for kind, records in pipelines.items():
        kept = []
        for record in records.values():
            vs, _, ps, _ = struct.unpack('<QQQQ', record[8:40])
            if vs in recipes and (ps == 0 or ps in recipes):
                kept.append(record)
        out_pipelines[kind] = sorted(kept)

    entries = sorted({r[2] for r in recipes.values()})
    lines = [
        '// Generated by tools/make_shader_prep.py: do not edit. No game data: shader hashes,',
        '// where each shader is in the game files, the words the game rewrites at run time, and',
        '// pipeline descriptions (render states). See src/fifastreet3_shader_prep.cpp.',
        f'// {len(recipes)} of {len(shaders)} shaders, '
        + ', '.join(f'{k} {len(v)} of {len(pipelines[k])} pipelines' for k, v in out_pipelines.items()),
        '',
        'constexpr const char* kPrepArchives[] = {' + ', '.join(
            '"game:\\\\' + a.replace('/', '\\\\') + '"' for a in ARCHIVES) + '};',
        'constexpr const char* kPrepEntries[] = {',
    ] + [f'    "{e}",' for e in entries] + ['};', '']
    patch_list = []
    lines.append('constexpr PrepShader kPrepShaders[] = {')
    for h, (t, ai, name, o, n, patches) in sorted(recipes.items()):
        lines.append(f'    {{0x{h:016X}ull, {t}, {ai}, {entries.index(name)}, {o}, {n}, '
                     f'{len(patch_list)}, {len(patches)}}},')
        patch_list += patches
    lines += ['};', '', 'constexpr PrepPatch kPrepPatches[] = {']
    for i in range(0, len(patch_list), 6):
        lines.append('    ' + ' '.join(f'{{{w}, 0x{v:08X}}},' for w, v in patch_list[i:i + 6]))
    lines += ['};', '']

    def byte_array(name, data):
        lines.append(f'constexpr uint8_t {name}[] = {{')
        for i in range(0, len(data), 20):
            lines.append('    ' + ' '.join(f'0x{b:02X},' for b in data[i:i + 20]))
        lines.append('};')

    byte_array('kPrepXshHeader', xsh_header)
    for kind in ('fbo', 'fsi'):
        cap = kind.capitalize()
        byte_array(f'kPrepXpsoHeader{cap}', xpso_headers.get(kind, b'XEPS' + b'\0' * 8))
        byte_array(f'kPrepPipelines{cap}', b''.join(out_pipelines[kind]) or b'\0')
        lines.append(f'constexpr size_t kPrepPipelineCount{cap} = {len(out_pipelines[kind])};')
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src',
                       'fifastreet3_shader_prep.inc')
    with open(out, 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print(lines[3])


if __name__ == '__main__':
    main()
