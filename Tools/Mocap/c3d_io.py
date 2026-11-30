"""Minimal C3D reader/writer for Vicon Nexus exports (Intel byte order, float or int point data).

read_c3d(path) -> dict(labels=[...], points=float32 array (frames, markers, 4) [x, y, z, residual], rate=Hz,
                      first_frame=int, units=str, raw=bytes, header/parameter offsets for rewriting)
write_points(src_path, dst_path, points) rewrites only the point block of a float C3D, keeping header and parameters,
so the result opens in MotionBuilder exactly like the source. Gaps are residual < 0 (x, y, z = 0).
"""
import struct

import numpy as np


def _params(buf, start_block):
    off = (start_block - 1) * 512
    proc = buf[off + 3]
    assert proc == 84, f'only Intel C3D supported (processor {proc})'
    p = off + 4
    groups, params = {}, {}
    while True:
        nlen = struct.unpack('b', buf[p:p + 1])[0]
        gid = struct.unpack('b', buf[p + 1:p + 2])[0]
        if nlen == 0:
            break
        name = buf[p + 2:p + 2 + abs(nlen)].decode('latin-1').upper()
        q = p + 2 + abs(nlen)
        nxt = struct.unpack('<h', buf[q:q + 2])[0]
        body = q + 2
        if gid < 0:
            groups[-gid] = name
        else:
            dtype = struct.unpack('b', buf[body:body + 1])[0]
            nd = buf[body + 1]
            dims = list(buf[body + 2:body + 2 + nd])
            data_off = body + 2 + nd
            n = 1
            for d in dims:
                n *= d
            size = abs(dtype) * n
            raw = buf[data_off:data_off + size]
            params[(gid, name)] = dict(dtype=dtype, dims=dims, raw=raw, offset=data_off)
        if nxt == 0:
            break
        p = q + nxt
    out = {}
    for (gid, name), v in params.items():
        out[f'{groups.get(gid, gid)}:{name}'] = v
    return out


def _value(par):
    dt, dims, raw = par['dtype'], par['dims'], par['raw']
    if dt == -1:
        if len(dims) <= 1:
            return raw.decode('latin-1').strip()
        w = dims[0]
        return [raw[i * w:(i + 1) * w].decode('latin-1').strip() for i in range(len(raw) // w)]
    fmt = {1: 'b', 2: 'h', 4: 'f'}[dt]
    vals = struct.unpack('<' + fmt * (len(raw) // dt), raw)
    return vals


def read_c3d(path):
    buf = open(path, 'rb').read()
    pblock = buf[0]
    nmark, nanalog, first, last, maxgap, scale, dstart, an_per, rate = struct.unpack('<hhhhhfhhf', buf[2:24])
    P = _params(buf, pblock)
    labels = list(_value(P['POINT:LABELS']))
    for extra in ('POINT:LABELS2', 'POINT:LABELS3'):
        if extra in P:
            labels += list(_value(P[extra]))
    used = _value(P['POINT:USED'])[0]
    labels = labels[:used]
    nframes = last - first + 1
    units = _value(P['POINT:UNITS']) if 'POINT:UNITS' in P else ''
    off = (dstart - 1) * 512
    if scale < 0:
        per_frame = nmark * 4 * 4 + nanalog * 4
        pts = np.zeros((nframes, nmark, 4), np.float32)
        for f in range(nframes):
            a = off + f * per_frame
            pts[f] = np.frombuffer(buf, '<f4', nmark * 4, a).reshape(nmark, 4)
        # residual word: low byte = residual*|scale|, negative = invalid
        resid = pts[:, :, 3].astype(np.int32)
        res = (resid & 0xFF).astype(np.float32) * abs(scale)
        res[resid < 0] = -1
        res[(resid >> 8) & 0x80 != 0] = -1
        pts[:, :, 3] = np.where(pts[:, :, 3] < 0, -1, res)
    else:
        per_frame = nmark * 4 * 2 + nanalog * 2
        pts = np.zeros((nframes, nmark, 4), np.float32)
        for f in range(nframes):
            a = off + f * per_frame
            raw = np.frombuffer(buf, '<i2', nmark * 4, a).reshape(nmark, 4).astype(np.float32)
            raw[:, :3] *= scale
            pts[f] = raw
    return dict(labels=labels, points=pts, rate=rate, first_frame=first, units=units, scale=scale,
                data_offset=off, per_frame=per_frame, nmark=nmark, params=P, buf=buf)


def write_points(src, dst, points, labels=None):
    """Write a copy of float C3D src with its point xyz/residual replaced (gaps: residual -1), and optionally its point
    labels renamed (one per slot in POINT:LABELS, each fitting the parameter's fixed width)."""
    c = read_c3d(src)
    assert c['scale'] < 0, 'float C3D only'
    buf = bytearray(c['buf'])
    nmark = c['nmark']
    assert points.shape[1] == nmark and points.shape[0] == c['points'].shape[0]
    if labels is not None:
        par = c['params']['POINT:LABELS']
        w, n = par['dims'][0], par['dims'][1]
        assert len(labels) <= n and all(len(l) <= w for l in labels), 'labels must fit POINT:LABELS'
        for i, l in enumerate(labels):
            buf[par['offset'] + i * w:par['offset'] + (i + 1) * w] = l.ljust(w).encode('latin-1')
    for f in range(points.shape[0]):
        a = c['data_offset'] + f * c['per_frame']
        frame = points[f].astype(np.float32).copy()
        gap = frame[:, 3] < 0
        frame[gap, :3] = 0.0
        frame[gap, 3] = -1.0
        frame[~gap, 3] = 0.0     # residual 0 = valid, camera mask cleared
        buf[a:a + nmark * 16] = frame.tobytes()
    open(dst, 'wb').write(bytes(buf))


def write_c3d(dst, labels, points, rate, first_frame=1, units='mm'):
    """Write a new float (Intel) C3D with just these points: labels (n), points (frames, n, 4), residual < 0 = gap."""
    n = len(labels)
    frames = points.shape[0]
    w = max(4, max(len(l) for l in labels))

    def entry(name, gid, dtype, dims, data, desc=b''):
        nm = name.encode('latin-1')
        body = struct.pack('<bB', dtype, len(dims)) + bytes(dims) + data + struct.pack('<B', len(desc)) + desc
        return struct.pack('<bb', len(nm), gid) + nm, body

    def group(name, gid):
        nm = name.encode('latin-1')
        return struct.pack('<bb', len(nm), -gid) + nm, struct.pack('<B', 0)

    def chars(strings, width):
        return b''.join(s.ljust(width).encode('latin-1') for s in strings)

    items = [group('POINT', 1),
             entry('USED', 1, 2, [], struct.pack('<h', n)),
             entry('FRAMES', 1, 2, [], struct.pack('<h', frames)),
             entry('SCALE', 1, 4, [], struct.pack('<f', -1.0)),
             entry('RATE', 1, 4, [], struct.pack('<f', rate)),
             entry('DATA_START', 1, 2, [], struct.pack('<h', 0)),   # patched below
             entry('UNITS', 1, -1, [len(units)], units.encode('latin-1')),
             entry('LABELS', 1, -1, [w, n], chars(labels, w)),
             entry('DESCRIPTIONS', 1, -1, [w, n], chars([''] * n, w)),
             group('ANALOG', 2),
             entry('USED', 2, 2, [], struct.pack('<h', 0)),
             entry('RATE', 2, 4, [], struct.pack('<f', rate)),
             group('TRIAL', 3),
             entry('ACTUAL_START_FIELD', 3, 2, [2], struct.pack('<hh', first_frame & 0xFFFF, 0)),
             entry('ACTUAL_END_FIELD', 3, 2, [2], struct.pack('<hh', (first_frame + frames - 1) & 0xFFFF, 0))]
    size = 4 + sum(len(h) + 2 + len(b) for h, b in items) + 2
    nblocks = (size + 511) // 512
    data_start = 2 + nblocks
    par = bytearray()
    for i, (h, b) in enumerate(items):
        if h.endswith(b'DATA_START') and h[1] == 1:
            b = struct.pack('<bB', 2, 0) + struct.pack('<h', data_start) + struct.pack('<B', 0)
        nxt = 0 if i == len(items) - 1 else 2 + len(b)
        par += h + struct.pack('<h', nxt) + b
    par = bytes([1, 0x50, nblocks, 84]) + par
    par = par.ljust(nblocks * 512, b'\0')
    hdr = bytearray(512)
    struct.pack_into('<BBhhhhhfhhf', hdr, 0, 2, 0x50, n, 0, first_frame, first_frame + frames - 1, 10, -1.0, data_start, 0, rate)
    struct.pack_into('<h', hdr, 2 * 149 - 2 + 2, 0)
    P = points.astype(np.float32).copy()
    gap = P[:, :, 3] < 0
    P[gap, :3] = 0
    P[:, :, 3] = np.where(gap, -1.0, 0.0)
    data = P.tobytes()
    with open(dst, 'wb') as f:
        f.write(bytes(hdr) + par + data.ljust(((len(data) + 511) // 512) * 512, b'\0'))
