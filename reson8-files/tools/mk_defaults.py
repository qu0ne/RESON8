# Regenerates firmware/src/warp8/w8_defaults.h from warp8/defaults/*.reson8 (saved with the companion app).
import json, base64, sys
D = sys.argv[1] if len(sys.argv) > 1 else '../../defaults/'
pj = json.load(open(D + 'RESON8 starter project.reson8'))['projects'][0]
pt = json.load(open(D + 'RESON8 default patches.reson8'))
pb = base64.b64decode(pj['data'])
out = ['/* RESON8 defaults, made by r0dian / qu0ne and saved with the companion app (warp8/defaults, .reson8 files).',
       " * The starter project, as the store keeps a project (pj_write's form); the patches, as patch_t records. Regenerate: tools/mk_defaults.py */",
       '#define STARTER_LEN %du' % len(pb), 'static const uint8_t STARTER[STARTER_LEN] = {']
out += ['    ' + ', '.join('0x%02X' % b for b in pb[i:i + 24]) + ',' for i in range(0, len(pb), 24)]
out.append('};')
recs = [(p['slot'] - 1, base64.b64decode(p['data'])) for p in pt['patches']]
out += ['#define DEF_PATCH_SIZE %du' % pt['patchSize'], '#define DEF_PATCHES %du' % len(recs),
        'static const uint8_t DEF_PATCH_AT[DEF_PATCHES] = {%s};' % ', '.join(str(s) for s, _ in recs),
        'static const uint8_t DEF_PATCH[DEF_PATCHES][DEF_PATCH_SIZE] = {']
out += ['    {' + ', '.join('0x%02X' % b for b in r) + '},' for _, r in recs]
out.append('};')
open('../firmware/src/warp8/w8_defaults.h', 'w').write('\n'.join(out) + '\n')
