#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Portable PNG central viewport check; no Pillow, AppKit or network required.

Only 8-bit, non-interlaced RGB/RGBA PNGs are accepted, as emitted by the
Mac ImageRenderer fixture. Sidebar, top bar, footer and preview banner are
excluded. Matching Swift acceptance metrics also run before any preview is
written, so a file-size-only pass cannot conceal a blank central viewport.
"""
from pathlib import Path
import argparse
import struct
import sys
import zlib

EXPECTED = {
    'servers-en.png': (1280, 800),
    'setup-cs.png': (1280, 800),
    'empty-en-compact.png': (940, 700),
    'host-cs.png': (1280, 800),
}

def png_rows(file):
    if file.stat().st_size > 64*1024*1024:
        raise ValueError("Oversized PNG")
    raw = file.read_bytes()
    if raw[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('Invalid or oversized PNG')
    pos = 8
    ihdr = None
    chunks = []
    ended = False
    while pos + 12 <= len(raw):
        length, kind = struct.unpack_from('!I4s', raw, pos)
        if length > len(raw)-pos-12:
            raise ValueError('Truncated chunk')
        data = raw[pos+8:pos+8+length]
        crc, = struct.unpack_from('!I', raw, pos+8+length)
        if zlib.crc32(kind + data) != crc:
            raise ValueError('PNG CRC mismatch')
        pos += length+12
        if kind == b'IHDR':
            if ihdr is not None or length != 13:
                raise ValueError('Invalid PNG header')
            ihdr = struct.unpack('!IIBBBBB', data)
        elif kind == b'IDAT':
            if ihdr is None:
                raise ValueError('IDAT before IHDR')
            chunks.append(data)
        elif kind == b'IEND':
            if length != 0 or pos != len(raw):
                raise ValueError('Invalid end chunk')
            ended = True
            break
    if ihdr is None or not chunks or not ended:
        raise ValueError('Missing PNG data')
    w,h,depth,typ,compression,filter_method,interlace = ihdr
    if not (880 <= w <= 4096 and 620 <= h <= 4096 and depth == 8 and typ in (2,6)
            and compression == filter_method == interlace == 0):
        raise ValueError('Unsupported preview PNG layout')
    bpp = 3 if typ == 2 else 4
    width_bytes = w*bpp
    expected = (width_bytes+1)*h
    decompressor = zlib.decompressobj()
    stream = decompressor.decompress(b''.join(chunks), expected+1)
    if len(stream) != expected or not decompressor.eof or decompressor.unused_data:
        raise ValueError('Unexpected decompressed size')
    def rows():
        prev = bytearray(width_bytes)
        for y in range(h):
            start = y*(width_bytes+1)
            f = stream[start]
            row = bytearray(stream[start+1:start+1+width_bytes])
            if f == 1:  # Sub
                for i in range(bpp,width_bytes):
                    row[i] = (row[i]+row[i-bpp]) & 255
            elif f == 2:  # Up
                for i in range(width_bytes):
                    row[i] = (row[i]+prev[i]) & 255
            elif f == 3:  # Average
                for i in range(width_bytes):
                    left = row[i-bpp] if i >= bpp else 0
                    row[i] = (row[i]+((left+prev[i])//2)) & 255
            elif f == 4:  # Paeth
                for i in range(width_bytes):
                    a = row[i-bpp] if i >= bpp else 0
                    b = prev[i]
                    c = prev[i-bpp] if i >= bpp else 0
                    p = a+b-c
                    pa,pb,pc = abs(p-a),abs(p-b),abs(p-c)
                    row[i] = (row[i]+(a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
            elif f != 0:
                raise ValueError('Unknown row filter')
            prev = row
            yield row
    return w,h,bpp,rows()

def content_metrics(w,h,bpp,rows):
    y0,y1 = 100,h-90
    n = bright = 0
    total = squares = 0.0
    colors = set()
    bands = [0]*5
    placeholder_yellow = longest_placeholder_run = 0
    for y,row in enumerate(rows):
        if not y0 <= y < y1 or (y-y0)%2:
            continue
        yellow_run = 0
        for x in range(236,w-20,2):
            i=x*bpp
            r,g,b=row[i:i+3]
            if bpp == 4:
                alpha=row[i+3]
                r,g,b=(r*alpha//255,g*alpha//255,b*alpha//255)
            # Saturated AppKit forbidden-view marker, not brand gold.
            if r >= 253 and 202 <= g <= 206 and b <= 3:
                placeholder_yellow += 1
                yellow_run += 1
                longest_placeholder_run = max(longest_placeholder_run,yellow_run)
            else:
                yellow_run = 0
            light=(r+g+b)/765.0
            n+=1
            total+=light
            squares+=light*light
            colors.add((r//8)*1024+(g//8)*32+b//8)
            if light >= .40:
                bright+=1
                bands[min(4,(y-y0)*5//(y1-y0))]+=1
    variance = max(0,squares/n-(total/n)**2) if n else 0
    populated=sum(c>=12 for c in bands)
    passed=(n>0 and bright>=max(60,n*15//10_000) and len(colors)>=12
            and populated>=3 and variance>=.0008
            and (placeholder_yellow < 100 or longest_placeholder_run < 16))
    return passed,n,bright,len(colors),populated,variance,placeholder_yellow,longest_placeholder_run

def check(path):
    w,h,bpp,rows=png_rows(path)
    if path.name in EXPECTED and (w,h)!=EXPECTED[path.name]:
        raise ValueError(f'Expected {EXPECTED[path.name]}, got {(w,h)}')
    okay,n,bright,colors,bands,var,yellow,longest=content_metrics(w,h,bpp,rows)
    print(f'{"PASS" if okay else "FAIL"} {path.name}: {bright}/{n} bright, {colors} color bins, {bands}/5 bands, variance {var:.6f}, placeholder yellow {yellow}, run {longest}')
    return okay

def selftest():
    # Synthetic numeric controls are checker unit tests only, not dashboard images.
    w,h=940,700
    base=bytearray([28,30,34,255]*w)
    assert not content_metrics(w,h,4,(base for _ in range(h)))[0], 'uniform blank accepted'
    def lone_heading():
        for y in range(h):
            row=bytearray(base)
            if 110<=y<145:
                for x in range(250,480):
                    color=80+(x%22)*8
                    row[x*4:x*4+3]=bytes([color]*3)
            yield row
    assert not content_metrics(w,h,4,lone_heading())[0], 'isolated heading accepted'
    def spread():
        for y in range(h):
            row=bytearray(base)
            if 110<=y<600 and y%30<10:
                for x in range(250,850):
                    color=112+((x//2)%18)*8
                    row[x*4:x*4+3]=bytes([color]*3)
            yield row
    assert content_metrics(w,h,4,spread())[0], 'nonuniform distributed control rejected'
    def forbidden():
        for y,row in enumerate(spread()):
            if 240<=y<268:
                row[650*4:850*4]=bytes([255,204,0,255]*200)
            yield row
    assert not content_metrics(w,h,4,forbidden())[0], 'unsupported yellow field marker accepted'
    print('PASS checker controls: uniform blank, isolated heading and yellow field marker refused; distributed detail accepted')

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('paths',nargs='*',type=Path)
    parser.add_argument('--self-test',action='store_true')
    args=parser.parse_args()
    if args.self_test:
        selftest()
    if not args.paths and not args.self_test:
        parser.error('Specify the preview PNG(s), their directory, or --self-test')
    passed=True
    for path in args.paths:
        files=[path/name for name in EXPECTED] if path.is_dir() else [path]
        for file in files:
            try:
                passed=check(file) and passed
            except (OSError,ValueError,struct.error,zlib.error) as e:
                print(f'FAIL {file.name}: {e}',file=sys.stderr)
                passed=False
    return 0 if passed else 1

if __name__=='__main__':
    sys.exit(main())
