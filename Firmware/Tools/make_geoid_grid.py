#!/usr/bin/env python3
"""
Build Firmware/RTK_Everywhere/GeoidGrid.h: a reduced resolution, compressed copy of the NOAA NGS
GEOID18 geoid model, used by the firmware to look up the geoid separation without internet access.

Inputs are the GEOID18 GeoTIFF grids published by the PROJ project (converted from the NGS binary
grids, 1 arc-minute spacing):
    https://cdn.proj.org/us_noaa_g2018u0.tif   Conterminous US (CONUS)
    https://cdn.proj.org/us_noaa_g2018p0.tif   Puerto Rico and the US Virgin Islands

Usage:
    python make_geoid_grid.py <g2018u0.tif> <g2018p0.tif> [--step 5] [--unit 0.005] [--out GeoidGrid.h]

Requires numpy and tifffile. The grids use deflate with the floating point predictor; the small
decoder below avoids needing the imagecodecs package.

Encoding (decoded by geoidGridLookup() in menuGeoid.ino):
  * The 1' grid is decimated to every <step> points (5 = 5 arc-minutes, about 9 km).
  * Each value is quantized to <unit> meters (5 mm) and stored as a signed integer.
  * Row 0 is the northern edge, column 0 is the western edge.
  * Each row is encoded on its own, starting on a byte boundary, so any row can be decoded
    without the others:
        byte 0      Rice parameter k
        bytes 1-2   value of column 0 (int16, little endian)
        bytes 3-4   value of column 1 minus column 0 (int16, little endian)
        bits        columns 2 onward: the second difference (d[c] - d[c-1], where d is the first
                    difference), zigzag mapped (0, -1, 1, -2, ... -> 0, 1, 2, 3, ...), then Rice
                    coded: (z >> k) one bits, a zero bit, then the low k bits of z, MSB first.
  * rowOffsets[r] is the byte offset of row r in the data array.

The interpolation is Catmull-Rom bicubic over the 4 x 4 surrounding grid points. The script reports
the error of the decoded, interpolated grid against every point of the original 1' grid.
"""

import argparse
import datetime
import sys
import zlib

import numpy as np
import tifffile


def read_float_tiff(path):
    """Read a deflate + floating point predictor (3) float32 GeoTIFF.
    Returns (grid, north, west, spacing) with longitudes converted to -180..180."""
    tif = tifffile.TiffFile(path)
    page = tif.pages[0]
    if page.dtype != np.float32:
        sys.exit('%s: expected float32 samples' % path)
    height, width = page.shape[:2]
    out = np.full((height, width), np.nan, dtype=np.float32)
    if page.predictor == 1:
        out[:, :] = page.asarray()
    elif page.predictor == 3:
        fh = tif.filehandle
        if page.is_tiled:
            th, tw = page.tilelength, page.tilewidth
        else:
            th, tw = page.rowsperstrip, width
        tilesAcross = (width + tw - 1) // tw
        for i, (offset, count) in enumerate(zip(page.dataoffsets, page.databytecounts)):
            fh.seek(offset)
            raw = zlib.decompress(fh.read(count))
            rowsHere = len(raw) // (tw * 4)
            b = np.frombuffer(raw, dtype=np.uint8).reshape(rowsHere, tw * 4)
            b = np.cumsum(b, axis=1, dtype=np.uint64).astype(np.uint8)  # Undo the byte differencing
            planes = b.reshape(rowsHere, 4, tw)  # Bytes grouped most significant first
            vals = (planes[:, 0, :].astype(np.uint32) << 24 | planes[:, 1, :].astype(np.uint32) << 16
                    | planes[:, 2, :].astype(np.uint32) << 8 | planes[:, 3, :].astype(np.uint32))
            f = vals.view(np.float32)
            if page.is_tiled:
                r0, c0 = (i // tilesAcross) * th, (i % tilesAcross) * tw
            else:
                r0, c0 = i * th, 0
            rr = min(rowsHere, height - r0)
            cc = min(tw, width - c0)
            out[r0:r0 + rr, c0:c0 + cc] = f[:rr, :cc]
    else:
        sys.exit('%s: unsupported predictor %d' % (path, page.predictor))

    scale = page.tags['ModelPixelScaleTag'].value
    tie = page.tags['ModelTiepointTag'].value
    spacing = round(scale[0] * 3600) / 3600  # Arc-seconds, rounded
    west = tie[3]
    if west > 180:
        west -= 360
    north = tie[4]
    if not np.all(np.isfinite(out)):
        sys.exit('%s: grid has missing values, not supported by the encoder' % path)
    return out.astype(np.float64), round(north, 6), round(west, 6), spacing


def zigzag(v):
    return np.where(v >= 0, 2 * v, -2 * v - 1)


def encode_row(q):
    """Encode one row of quantized values. Returns bytes."""
    d = np.diff(q)
    d2 = np.diff(d)
    z = zigzag(d2).astype(np.int64)
    best = min(range(16), key=lambda k: int(np.sum((z >> k) + 1 + k)))
    out = bytearray([best])
    out += int(q[0]).to_bytes(2, 'little', signed=True)
    out += int(d[0]).to_bytes(2, 'little', signed=True)
    acc = 0
    nbits = 0
    for v in z:
        v = int(v)
        for _ in range(v >> best):
            acc = (acc << 1) | 1
            nbits += 1
        acc <<= 1
        nbits += 1
        acc = (acc << best) | (v & ((1 << best) - 1))
        nbits += best
        while nbits >= 8:
            out.append((acc >> (nbits - 8)) & 0xff)
            nbits -= 8
            acc &= (1 << nbits) - 1
    if nbits:
        out.append((acc << (8 - nbits)) & 0xff)
    return bytes(out)


def decode_row(data, offset, cols):
    """Python copy of the firmware decoder, used to check the encoded data."""
    k = data[offset]
    v = int.from_bytes(data[offset + 1:offset + 3], 'little', signed=True)
    d = int.from_bytes(data[offset + 3:offset + 5], 'little', signed=True)
    values = [v, v + d]
    v += d
    pos = (offset + 5) * 8
    for _ in range(cols - 2):
        z = 0
        while (data[pos >> 3] >> (7 - (pos & 7))) & 1:
            z += 1
            pos += 1
        pos += 1
        r = 0
        for _ in range(k):
            r = (r << 1) | ((data[pos >> 3] >> (7 - (pos & 7))) & 1)
            pos += 1
        z = (z << k) | r
        d += (z >> 1) if (z & 1) == 0 else -((z + 1) >> 1)
        v += d
        values.append(v)
    return np.array(values)


def catmull_rom(t):
    return np.stack([(-t ** 3 + 2 * t ** 2 - t) / 2, (3 * t ** 3 - 5 * t ** 2 + 2) / 2,
                     (-3 * t ** 3 + 4 * t ** 2 + t) / 2, (t ** 3 - t ** 2) / 2])


def interpolate(coarse, rowF, colF):
    """Bicubic interpolation of coarse at fractional row/col arrays, edge indexes clamped."""
    rows, cols = coarse.shape
    r0 = np.floor(rowF).astype(int)
    c0 = np.floor(colF).astype(int)
    wr = catmull_rom(rowF - r0)
    wc = catmull_rom(colF - c0)
    est = np.zeros(np.broadcast(rowF[:, None], colF[None, :]).shape)
    for a in range(4):
        ri = np.clip(r0 + a - 1, 0, rows - 1)
        for b in range(4):
            ci = np.clip(c0 + b - 1, 0, cols - 1)
            est += wr[a][:, None] * wc[b][None, :] * coarse[ri][:, ci]
    return est


def build(path, name, step, unit):
    fine, north, west, spacing = read_float_tiff(path)
    coarse = fine[::step, ::step]
    rows, cols = coarse.shape
    q = np.round(coarse / unit).astype(np.int64)
    if q.min() < -32768 or q.max() > 32767:
        sys.exit('%s: values do not fit int16 at a %g m unit' % (path, unit))

    data = bytearray()
    offsets = []
    for r in range(rows):
        offsets.append(len(data))
        data += encode_row(q[r])

    # Check the encoding round trips exactly
    decoded = np.array([decode_row(data, offsets[r], cols) for r in range(rows)])
    if not np.array_equal(decoded, q):
        sys.exit('%s: decoder mismatch' % path)

    # Error of the decoded, interpolated grid at every 1' point
    fineRows = np.arange(fine.shape[0])
    fineCols = np.arange(fine.shape[1])
    errMax = 0.0
    errs = []
    chunk = 64
    for start in range(0, len(fineRows), chunk):
        fr = fineRows[start:start + chunk]
        est = interpolate(decoded * unit, fr / step, fineCols / step)
        e = np.abs(est - fine[fr])
        errs.append(e.ravel())
        errMax = max(errMax, e.max())
    errs = np.concatenate(errs)
    p50, p95, p99 = np.percentile(errs, [50, 95, 99])

    south = north - (rows - 1) * spacing * step
    east = west + (cols - 1) * spacing * step
    info = dict(name=name, north=north, south=round(south, 6), west=west, east=round(east, 6),
                spacing=spacing * step, rows=rows, cols=cols, data=bytes(data), offsets=offsets,
                p50=p50, p95=p95, p99=p99, max=errMax, fineValid=fine)
    print('%s: %d x %d points, %.0f KB, lat %.3f..%.3f lon %.3f..%.3f' % (
        name, rows, cols, len(data) / 1024, south, north, west, east))
    print('    error vs 1\' grid: p50 %.4f p95 %.4f p99 %.4f max %.4f m' % (p50, p95, p99, errMax))
    return info


def c_bytes(data, indent='    '):
    lines = []
    for i in range(0, len(data), 24):
        lines.append(indent + ','.join('0x%02x' % b for b in data[i:i + 24]) + ',')
    return '\n'.join(lines)


def c_offsets(offsets, indent='    '):
    lines = []
    for i in range(0, len(offsets), 12):
        lines.append(indent + ','.join('%d' % o for o in offsets[i:i + 12]) + ',')
    return '\n'.join(lines)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('conus', help='us_noaa_g2018u0.tif')
    ap.add_argument('prvi', help='us_noaa_g2018p0.tif')
    ap.add_argument('--step', type=int, default=5, help='Decimation of the 1 arc-minute grid')
    ap.add_argument('--unit', type=float, default=0.005, help='Quantization in meters')
    ap.add_argument('--out', default='../RTK_Everywhere/GeoidGrid.h')
    args = ap.parse_args()

    grids = [build(args.conus, 'GEOID18 CONUS', args.step, args.unit),
             build(args.prvi, 'GEOID18 PRVI', args.step, args.unit)]
    worst = max(g['max'] for g in grids)
    typical = max(g['p50'] for g in grids)
    total = sum(len(g['data']) + 4 * len(g['offsets']) for g in grids)
    print('Total %.0f KB, worst case error %.1f cm' % (total / 1024, worst * 100))

    out = []
    out.append('// GEOID18 geoid separation grids, %d arc-minute spacing, %g mm resolution' % (
        args.step, args.unit * 1000))
    out.append('// Generated by Firmware/Tools/make_geoid_grid.py on %s. Do not edit.' %
               datetime.date.today().isoformat())
    out.append('// Source: NOAA National Geodetic Survey GEOID18 (via cdn.proj.org us_noaa_g2018u0.tif and')
    out.append('// us_noaa_g2018p0.tif). GEOID18 converts NAD83(2011) ellipsoid heights to NAVD88 (CONUS)')
    out.append('// or PRVD02 / VIVD09 (Puerto Rico, US Virgin Islands) heights.')
    out.append('// Bicubic interpolation error against the full 1\' grid: typical (median) %.1f mm,' % (typical * 1000))
    out.append('// 99%% of points within %.1f cm, worst case %.1f cm.' % (
        max(g['p99'] for g in grids) * 100, worst * 100))
    out.append('// See make_geoid_grid.py for the encoding.')
    out.append('')
    out.append('#ifndef _RTK_GEOID_GRID_H')
    out.append('#define _RTK_GEOID_GRID_H')
    out.append('')
    out.append('#define GEOID_GRID_P99_CM %d // 99%% of locations are within this, to the nearest cm' % int(round(
        max(g['p99'] for g in grids) * 100)))
    out.append('#define GEOID_GRID_WORST_CASE_CM %d // Largest interpolation error, to the nearest cm' % int(round(worst * 100)))
    out.append('')
    out.append('typedef struct _GEOID_GRID')
    out.append('{')
    out.append('    const char *name;')
    out.append('    double north;      // Degrees, latitude of row 0')
    out.append('    double west;       // Degrees, longitude of column 0')
    out.append('    double spacing;    // Degrees between grid points')
    out.append('    uint16_t rows;')
    out.append('    uint16_t cols;')
    out.append('    double unit;       // Meters per count')
    out.append('    const uint32_t *rowOffsets;')
    out.append('    const uint8_t *data;')
    out.append('} GEOID_GRID;')
    out.append('')
    for i, g in enumerate(grids):
        out.append('// %s: %d x %d, lat %.4f to %.4f, lon %.4f to %.4f' % (
            g['name'], g['rows'], g['cols'], g['south'], g['north'], g['west'], g['east']))
        out.append('static const uint32_t geoidGrid%dOffsets[%d] = {' % (i, len(g['offsets'])))
        out.append(c_offsets(g['offsets']))
        out.append('};')
        out.append('static const uint8_t geoidGrid%dData[%d] = {' % (i, len(g['data'])))
        out.append(c_bytes(g['data']))
        out.append('};')
        out.append('')
    out.append('static const GEOID_GRID geoidGrids[] = {')
    for i, g in enumerate(grids):
        out.append('    {"%s", %.10f, %.10f, %.12f, %d, %d, %g, geoidGrid%dOffsets, geoidGrid%dData},' % (
            g['name'], g['north'], g['west'], g['spacing'], g['rows'], g['cols'], args.unit, i, i))
    out.append('};')
    out.append('')
    out.append('#endif // _RTK_GEOID_GRID_H')
    out.append('')
    with open(args.out, 'w', newline='\n') as f:
        f.write('\n'.join(out))
    print('Wrote', args.out)


if __name__ == '__main__':
    main()
