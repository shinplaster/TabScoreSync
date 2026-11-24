# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
# Generates 1000-bar (or any length) .gp files for load-time measurements (see `scorerender --perf`).
# It repeats the bars of a real fixture with fresh ids and re-zips it. Python standard library only.
# Usage: python genperf.py <src.gp> <out.gp> <bars> <track list, e.g. 0 or 0,0,0,1,1,2,3,0> [--slim]
#   The track list picks tracks of the source (a repeated index duplicates the track). --slim drops the per-beat
#   pickup properties and the notes' ConcertPitch to keep a many-track score under the 32 MB XML limit.
# Repeats and section marks of the source master bars are removed. Output is not meant to be committed.

import copy, re, sys, zipfile
import xml.etree.ElementTree as ET

src, out, nbars, spec = sys.argv[1], sys.argv[2], int(sys.argv[3]), [int(x) for x in sys.argv[4].split(',')]
zin = zipfile.ZipFile(src)
root = ET.fromstring(zin.read('Content/score.gpif'))
by = lambda tag, child: {e.get('id'): e for e in root.find(tag).findall(child)}
bars, voices, beats, notes = by('Bars', 'Bar'), by('Voices', 'Voice'), by('Beats', 'Beat'), by('Notes', 'Note')
tracks = root.find('Tracks').findall('Track')
masters = root.find('MasterBars').findall('MasterBar')
staffcount = [len(t.find('Staves').findall('Staff')) for t in tracks]
offs = [sum(staffcount[:i]) for i in range(len(tracks))]

new = {k: [] for k in ('Bars', 'Voices', 'Beats', 'Notes')}
ctr = {k: 0 for k in new}
def nid(k):
    ctr[k] += 1
    return str(ctr[k] - 1)

def clone_bar(bid):
    bar = copy.deepcopy(bars[bid]); bar.set('id', nid('Bars'))
    vm = {}
    vids = bar.find('Voices').text.split()
    outv = []
    for v in vids:
        if v == '-1': outv.append(v); continue
        if v not in vm:
            vox = copy.deepcopy(voices[v]); vox.set('id', nid('Voices')); vm[v] = vox.get('id')
            bm = {}
            ob = []
            for b in vox.find('Beats').text.split():
                if b not in bm:
                    bt = copy.deepcopy(beats[b]); bt.set('id', nid('Beats')); bm[b] = bt.get('id')
                    ne = bt.find('Notes')
                    if ne is not None:
                        nn = []
                        for n in ne.text.split():
                            no = copy.deepcopy(notes[n]); no.set('id', nid('Notes')); nn.append(no.get('id')); new['Notes'].append(no)
                        ne.text = ' '.join(nn)
                    new['Beats'].append(bt)
                ob.append(bm[b])
            vox.find('Beats').text = ' '.join(ob)
            new['Voices'].append(vox)
        outv.append(vm[v])
    bar.find('Voices').text = ' '.join(outv)
    new['Bars'].append(bar)
    return bar.get('id')

out_tracks = []
for i, s in enumerate(spec):
    t = copy.deepcopy(tracks[s]); t.set('id', str(i))
    t.find('Name').text = (t.findtext('Name') or '') + (' #%d' % i if spec.count(s) > 1 else '')
    out_tracks.append(t)
out_masters = []
for i in range(nbars):
    m = copy.deepcopy(masters[i % len(masters)])
    for tag in ('Repeat', 'AlternateEndings', 'Directions', 'DoubleBar', 'Section'):
        for e in m.findall(tag): m.remove(e)
    src_bars = m.find('Bars').text.split()
    ids = []
    for s in spec:
        for k in range(staffcount[s]):
            ids.append(clone_bar(src_bars[offs[s] + k]))
    m.find('Bars').text = ' '.join(ids)
    out_masters.append(m)

def replace(tag, items):
    p = root.find(tag)
    for c in list(p): p.remove(c)
    for it in items: p.append(it)
replace('Tracks', out_tracks); replace('MasterBars', out_masters)
for k, v in new.items(): replace(k, v)
root.find('MasterTrack').find('Tracks').text = ' '.join(str(i) for i in range(len(spec)))
if '--slim' in sys.argv:
    for bt in new['Beats']:
        pr = bt.find('Properties')
        if pr is not None and all(p.get('name', '').startswith('PrimaryPickup') for p in pr): bt.remove(pr)
    for no in new['Notes']:
        pr = no.find('Properties')
        if pr is not None:
            for p in list(pr):
                if p.get('name') == 'ConcertPitch': pr.remove(p)
for e in root.iter():
    if e.text is not None and not e.text.strip() and len(e): e.text = None
    if e.tail is not None and not e.tail.strip(): e.tail = None
data = ET.tostring(root, encoding='utf-8', xml_declaration=True)
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as zo:
    for info in zin.infolist():
        if info.filename == 'Content/score.gpif': zo.writestr(info.filename, data)
        elif not info.is_dir(): zo.writestr(info.filename, zin.read(info.filename))
print(out, 'bars', nbars, 'xml MB', round(len(data) / 1e6, 2), 'nodes~', len(re.findall(b'<', data)), {k: len(v) for k, v in new.items()})
