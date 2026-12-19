#!/usr/bin/env python3
"""
bgcode.py - Convert G-code to Prusa binary G-code (.bgcode) and back

  bgcode.py part.gcode              Write part.bgcode
  bgcode.py part.bgcode             Write part.gcode
  bgcode.py part.bgcode out.gcode   Choose the output file
  bgcode.py --info part.bgcode      List the blocks in a file

Previews (thumbnails) are left out unless --thumbnails DIR is given. Then each
preview found in the input is also saved in DIR as an image file.

Binary G-code files from this script have the block layout PrusaSlicer writes:
file, printer, print and slicer metadata, then G-code blocks that are
MeatPack-encoded (keeping comments) and heatshrink-compressed (12/4), each with
a CRC32. Format: https://github.com/prusa3d/libbgcode/blob/main/doc/specifications.md

Needs the heatshrink2 module: pip install heatshrink2
"""

import argparse, base64, os, re, struct, sys, zlib

try:
    import heatshrink2 as heatshrink
except ImportError:
    heatshrink = None

MAGIC = b'GCDE'
VERSION = 1
CHECKSUM_NONE, CHECKSUM_CRC32 = 0, 1

BLOCK_NAMES = ['File metadata', 'G-code', 'Slicer metadata', 'Printer metadata', 'Print metadata', 'Thumbnail']
FILE_METADATA, GCODE, SLICER_METADATA, PRINTER_METADATA, PRINT_METADATA, THUMBNAIL = range(6)

COMPRESSION_NAMES = ['none', 'deflate', 'heatshrink 11/4', 'heatshrink 12/4']
COMPRESS_NONE, COMPRESS_DEFLATE, COMPRESS_HS11, COMPRESS_HS12 = range(4)

ENCODING_NAMES = ['none', 'MeatPack', 'MeatPack with comments']
ENCODE_NONE, ENCODE_MEATPACK, ENCODE_MEATPACK_COMMENTS = range(3)

IMAGE_TYPES = ['png', 'jpg', 'qoi']

# Largest MeatPack-encoded G-code block, as PrusaSlicer uses
GCODE_BLOCK_SIZE = 65536

# Printer metadata keys, in PrusaSlicer's binary G-code
PRINTER_KEYS = ('printer_model', 'filament_type', 'nozzle_diameter', 'bed_temperature', 'brim_width',
                'fill_density', 'layer_height', 'temperature', 'ironing', 'support_material',
                'max_layer_z', 'extruder_colour', 'filament used [mm]', 'filament used [g]',
                'estimated printing time (normal mode)', 'objects_info')

#
# MeatPack
#
MP_TABLE = b'0123456789. \nGX'
MP_SPACE_INDEX = 11
MP_COMMAND = 0xFF
MP_ENABLE_PACKING, MP_DISABLE_PACKING, MP_RESET_ALL = 0xFB, 0xFA, 0xF9
MP_ENABLE_NO_SPACES, MP_DISABLE_NO_SPACES = 0xF7, 0xF6

def meatpack_encode(text):
    """Pack G-code text, which must end with a newline. Starts with the 'enable packing' command."""
    out = bytearray([MP_COMMAND, MP_COMMAND, MP_ENABLE_PACKING])
    data = text.encode('latin-1', 'replace')
    for line in data.splitlines(keepends=True):
        for i in range(0, len(line), 2):
            a = line[i]
            b = line[i + 1] if i + 1 < len(line) else None
            ia = MP_TABLE.find(a)
            if b is None:               # Only a trailing newline is left. The decoder ignores the high nibble.
                out.append(ia)
                continue
            ib = MP_TABLE.find(b)
            if ia >= 0 and ib >= 0:
                out.append(ia | (ib << 4))
            elif ib >= 0:               # First character is a literal
                out += bytes([0x0F | (ib << 4), a])
            elif ia >= 0:               # Second character is a literal
                out += bytes([ia | 0xF0, b])
            else:                       # Both are literals
                out += bytes([0xFF, a, b])
    return bytes(out)

def meatpack_decode(data):
    """Unpack a MeatPack stream, as Marlin's MeatPack::decode_byte does."""
    out = bytearray()
    active = no_spaces = cmd_next = False
    cmd_count = full_count = 0
    second = None

    def char(i):
        return ord('E') if (no_spaces and i == MP_SPACE_INDEX) else MP_TABLE[i]

    for c in data:
        if c == MP_COMMAND:
            if cmd_count: cmd_next, cmd_count = True, 0
            else: cmd_count = 1
            continue
        if cmd_next:
            cmd_next = False
            if c == MP_ENABLE_PACKING: active = True
            elif c == MP_DISABLE_PACKING: active = False
            elif c == MP_RESET_ALL: active = no_spaces = False; second = None; full_count = 0
            elif c == MP_ENABLE_NO_SPACES: no_spaces = True
            elif c == MP_DISABLE_NO_SPACES: no_spaces = False
            continue
        todo = [MP_COMMAND, c] if cmd_count else [c]
        cmd_count = 0
        for c in todo:
            if not active:
                out.append(c)
            elif full_count:
                out.append(c)
                if second is not None: out.append(second); second = None
                full_count -= 1
            else:
                lo, hi = c & 0x0F, c >> 4
                if lo == 0x0F:
                    full_count += 1
                    if hi == 0x0F: full_count += 1
                    else: second = char(hi)
                else:
                    out.append(char(lo))
                    if char(lo) != ord('\n'):
                        if hi == 0x0F: full_count += 1
                        else: out.append(char(hi))
    return bytes(out)

def strip_comments(text):
    lines = []
    for line in text.splitlines():
        line = line.split(';', 1)[0].rstrip()
        if line: lines.append(line + '\n')
    return ''.join(lines)

#
# Blocks
#
def compress(data, compression):
    if compression == COMPRESS_NONE: return data
    if compression == COMPRESS_DEFLATE: return zlib.compress(data)
    return bytes(heatshrink.encode(data, window_sz2=11 if compression == COMPRESS_HS11 else 12, lookahead_sz2=4))

def decompress(data, compression, size):
    if compression == COMPRESS_NONE: return data
    if compression == COMPRESS_DEFLATE:
        try: return zlib.decompress(data)
        except zlib.error: return zlib.decompress(data, -15)
    if compression in (COMPRESS_HS11, COMPRESS_HS12):
        out = bytes(heatshrink.decode(data, window_sz2=11 if compression == COMPRESS_HS11 else 12, lookahead_sz2=4))
        return out[:size]
    raise ValueError('unknown compression %d' % compression)

def make_block(block_type, params, data, compression, checksum):
    packed = compress(data, compression)
    header = struct.pack('<HHI', block_type, compression, len(data))
    if compression != COMPRESS_NONE: header += struct.pack('<I', len(packed))
    block = header + params + packed
    if checksum == CHECKSUM_CRC32: block += struct.pack('<I', zlib.crc32(block))
    return block

def read_blocks(raw):
    """Yield (offset, type, compression, params, data, crc_ok) for each block."""
    if raw[:4] != MAGIC: raise ValueError('not a binary G-code file')
    version, checksum = struct.unpack_from('<IH', raw, 4)
    if version != VERSION: raise ValueError('unsupported version %d' % version)
    pos = 10
    while pos < len(raw):
        start = pos
        block_type, compression, usize = struct.unpack_from('<HHI', raw, pos)
        pos += 8
        csize = usize
        if compression != COMPRESS_NONE:
            csize, = struct.unpack_from('<I', raw, pos)
            pos += 4
        psize = 6 if block_type == THUMBNAIL else 2
        params = raw[pos:pos + psize]
        data = raw[pos + psize:pos + psize + csize]
        pos += psize + csize
        crc_ok = None
        if checksum == CHECKSUM_CRC32:
            crc_ok = struct.unpack_from('<I', raw, pos)[0] == zlib.crc32(raw[start:pos])
            pos += 4
        if pos > len(raw): raise ValueError('file is truncated')
        yield start, block_type, compression, usize, params, data, crc_ok

#
# G-code to binary G-code
#
THUMB_BEGIN = re.compile(r'^; thumbnail(?:_(\w+))? begin (\d+)x(\d+) \d+')
THUMB_END = re.compile(r'^; thumbnail(?:_\w+)? end')
META_LINE = re.compile(r'^; ([^=]+?) = (.*)$')

def save_thumbnail(folder, base, num, fmt, width, height, data):
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, '%s_%d_%dx%d.%s' % (base, num, width, height, fmt))
    with open(path, 'wb') as f: f.write(data)
    print('Saved preview %s' % path)

def encode(src, dst, args):
    if not heatshrink and args.compression != COMPRESS_NONE:
        sys.exit("The heatshrink2 module is needed. Use 'pip install heatshrink2' to install it.")

    with open(src, encoding='utf-8', errors='replace') as f: lines = f.read().splitlines()

    gcode, config, meta, thumbs = [], [], {}, []
    in_thumb = in_config = False
    for line in lines:
        if in_thumb:
            if THUMB_END.match(line): in_thumb = False; thumbs[-1][3] = base64.b64decode(''.join(thumbs[-1][3]))
            else: thumbs[-1][3].append(line[1:].strip())
            continue
        m = THUMB_BEGIN.match(line)
        if m:
            in_thumb = True
            thumbs.append([(m.group(1) or 'png').lower(), int(m.group(2)), int(m.group(3)), []])
            continue
        if line.startswith('; prusaslicer_config = begin'): in_config = True; continue
        if line.startswith('; prusaslicer_config = end'): in_config = False; continue
        if in_config:
            m = META_LINE.match(line)
            if m: config.append('%s=%s' % m.groups())
            continue
        m = META_LINE.match(line)
        if m: meta[m.group(1)] = m.group(2)
        gcode.append(line)

    if args.thumbnails:
        base = os.path.splitext(os.path.basename(src))[0]
        for n, (fmt, w, h, data) in enumerate(thumbs): save_thumbnail(args.thumbnails, base, n, fmt, w, h, data)

    checksum = CHECKSUM_NONE if args.no_crc else CHECKSUM_CRC32
    def ini(pairs): return ''.join('%s=%s\n' % kv for kv in pairs).encode()
    printer = [(k, meta[k]) for k in PRINTER_KEYS if k in meta]
    print_meta = [(k, v) for k, v in meta.items() if k not in PRINTER_KEYS]

    out = bytearray(MAGIC + struct.pack('<IH', VERSION, checksum))
    out += make_block(FILE_METADATA, struct.pack('<H', 0), ini([('Producer', 'Marlin bgcode.py')]), COMPRESS_NONE, checksum)
    out += make_block(PRINTER_METADATA, struct.pack('<H', 0), ini(printer), COMPRESS_NONE, checksum)
    out += make_block(PRINT_METADATA, struct.pack('<H', 0), ini(print_meta), COMPRESS_NONE, checksum)
    out += make_block(SLICER_METADATA, struct.pack('<H', 0), ''.join(c + '\n' for c in config).encode(), COMPRESS_NONE, checksum)

    # G-code blocks end on a line boundary and each one decodes on its own
    text = ''.join(l + '\n' for l in gcode)
    if args.encoding == ENCODE_MEATPACK: text = strip_comments(text)
    chunk, size, blocks = [], 0, 0
    def flush():
        nonlocal chunk, size, blocks
        if not chunk: return
        body = ''.join(chunk)
        data = body.encode('latin-1', 'replace') if args.encoding == ENCODE_NONE else meatpack_encode(body)
        out.extend(make_block(GCODE, struct.pack('<H', args.encoding), data, args.compression, checksum))
        chunk, size, blocks = [], 0, blocks + 1
    for line in text.splitlines(keepends=True):
        cost = len(line) if args.encoding == ENCODE_NONE else len(meatpack_encode(line)) - 3
        if size + cost + 3 > GCODE_BLOCK_SIZE: flush()
        chunk.append(line)
        size += cost
    flush()

    with open(dst, 'wb') as f: f.write(out)
    print('Wrote %s: %d G-code blocks, %d bytes (%d%% of %d)' % (dst, blocks, len(out), len(out) * 100 // max(1, os.path.getsize(src)), os.path.getsize(src)))

#
# Binary G-code to G-code
#
def decode(src, dst, args):
    with open(src, 'rb') as f: raw = f.read()
    base = os.path.splitext(os.path.basename(src))[0]
    out, header, thumb_num, bad_crc = bytearray(), [], 0, 0
    for offset, block_type, compression, usize, params, data, crc_ok in read_blocks(raw):
        if crc_ok is False:
            bad_crc += 1
            print('CRC error in the %s block at %d' % (BLOCK_NAMES[block_type] if block_type < len(BLOCK_NAMES) else block_type, offset), file=sys.stderr)
        if block_type > THUMBNAIL: sys.exit('Block type %d (encrypted or unknown) at %d is not supported' % (block_type, offset))
        if compression in (COMPRESS_HS11, COMPRESS_HS12) and not heatshrink:
            sys.exit("The heatshrink2 module is needed. Use 'pip install heatshrink2' to install it.")
        if block_type == THUMBNAIL:
            fmt, w, h = struct.unpack('<HHH', params)
            if args.thumbnails:
                save_thumbnail(args.thumbnails, base, thumb_num, IMAGE_TYPES[fmt] if fmt < len(IMAGE_TYPES) else 'bin', w, h, decompress(data, compression, usize))
            thumb_num += 1
            continue
        body = decompress(data, compression, usize)
        if block_type == GCODE:
            encoding, = struct.unpack('<H', params)
            out += body if encoding == ENCODE_NONE else meatpack_decode(body)
        elif args.metadata:
            header += ['; %s = %s' % tuple(l.split('=', 1)) for l in body.decode('utf-8', 'replace').splitlines() if '=' in l]
    with open(dst, 'wb') as f:
        if header: f.write(('\n'.join(header) + '\n').encode())
        f.write(out)
    print('Wrote %s: %d bytes of G-code' % (dst, len(out)))
    if bad_crc: sys.exit('%d block(s) failed the CRC check' % bad_crc)

def info(src):
    with open(src, 'rb') as f: raw = f.read()
    version, checksum = struct.unpack_from('<IH', raw, 4)
    print('%s: version %d, checksum %s' % (src, version, 'CRC32' if checksum == CHECKSUM_CRC32 else 'none'))
    for offset, block_type, compression, usize, params, data, crc_ok in read_blocks(raw):
        name = BLOCK_NAMES[block_type] if block_type < len(BLOCK_NAMES) else 'type %d' % block_type
        comp = COMPRESSION_NAMES[compression] if compression < len(COMPRESSION_NAMES) else str(compression)
        extra = ''
        if block_type == THUMBNAIL:
            fmt, w, h = struct.unpack('<HHH', params)
            extra = ' %dx%d %s' % (w, h, IMAGE_TYPES[fmt] if fmt < len(IMAGE_TYPES) else fmt)
        elif block_type == GCODE:
            encoding, = struct.unpack('<H', params)
            extra = ' ' + (ENCODING_NAMES[encoding] if encoding < len(ENCODING_NAMES) else str(encoding))
        crc = '' if crc_ok is None else (' CRC ok' if crc_ok else ' CRC ERROR')
        print('  %8d  %-16s %-15s %6d -> %6d%s%s' % (offset, name, comp, len(data), usize, extra, crc))

def main():
    parser = argparse.ArgumentParser(description='Convert G-code to Prusa binary G-code (.bgcode) and back.')
    parser.add_argument('input', help='a .gcode or .bgcode file. The direction is chosen from its contents.')
    parser.add_argument('output', nargs='?', help='output file (default: the input name with the other extension)')
    parser.add_argument('--info', action='store_true', help='list the blocks of a binary G-code file and exit')
    parser.add_argument('--thumbnails', metavar='DIR', help='save the previews in DIR (default: leave them out)')
    parser.add_argument('--metadata', action='store_true', help='decoding: put the metadata at the top as comments')
    parser.add_argument('--no-crc', action='store_true', help='encoding: leave out the block checksums')
    parser.add_argument('--compression', choices=['heatshrink12', 'heatshrink11', 'deflate', 'none'], default='heatshrink12',
                        help='encoding: G-code block compression (default: heatshrink12)')
    parser.add_argument('--encoding', choices=['meatpack-comments', 'meatpack', 'none'], default='meatpack-comments',
                        help='encoding: G-code block encoding (default: meatpack-comments)')
    args = parser.parse_args()

    args.compression = {'none': COMPRESS_NONE, 'deflate': COMPRESS_DEFLATE, 'heatshrink11': COMPRESS_HS11, 'heatshrink12': COMPRESS_HS12}[args.compression]
    args.encoding = {'none': ENCODE_NONE, 'meatpack': ENCODE_MEATPACK, 'meatpack-comments': ENCODE_MEATPACK_COMMENTS}[args.encoding]

    with open(args.input, 'rb') as f: is_binary = f.read(4) == MAGIC
    try:
        if args.info:
            if not is_binary: sys.exit('%s is not a binary G-code file' % args.input)
            return info(args.input)
        output = args.output or os.path.splitext(args.input)[0] + ('.gcode' if is_binary else '.bgcode')
        if os.path.abspath(output) == os.path.abspath(args.input): sys.exit('The output would overwrite the input')
        (decode if is_binary else encode)(args.input, output, args)
    except ValueError as e:
        sys.exit('%s: %s' % (args.input, e))

if __name__ == '__main__':
    main()
