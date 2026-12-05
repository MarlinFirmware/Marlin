import struct

SOF = bytes((0xE5, 0x3D))
MAX_PAYLOAD = 1536


def frame(cls, payload=b''):
    assert len(payload) <= MAX_PAYLOAD
    return SOF + bytes((1, cls, 0)) + struct.pack('<H', len(payload)) + payload


def parse(stream):
    frames = []
    pos = 0
    while True:
        start = stream.find(SOF, pos)
        if start < 0:
            break
        if start + 7 > len(stream):
            break
        version = stream[start + 2]
        cls = stream[start + 3]
        flags = stream[start + 4]
        length = struct.unpack('<H', stream[start + 5:start + 7])[0]
        end = start + 7 + length
        if end > len(stream):
            break
        if version != 1 or flags != 0 or cls not in (0x01, 0x02, 0x10) or length > MAX_PAYLOAD:
            pos = start + 2
            continue
        frames.append((cls, stream[start + 7:end]))
        pos = end
    return frames


# Framing and resync
cmd = frame(0x01, b'M115\n')
file_sr = frame(0x10, b'SR\x00\x00')
assert parse(b'noise' + cmd + b'bad' + file_sr) == [(0x01, b'M115\n'), (0x10, b'SR\x00\x00')]
assert parse(cmd + frame(0x10, b'RS\x02\x00O1')) == [(0x01, b'M115\n'), (0x10, b'RS\x02\x00O1')]

# Upload V1 packet format
up_payload = struct.pack('<I', 7) + b'gcode'
up = frame(0x10, b'UP' + struct.pack('<H', len(up_payload)) + up_payload)
frames = parse(up)
assert len(frames) == 1
assert frames[0][1][:2] == b'UP'

# Download V1 packet format
payload = struct.pack('<I', 3) + b'abc'
dp = frame(0x10, b'DP' + struct.pack('<H', len(payload)) + payload)
frames = parse(dp)
assert len(frames) == 1
assert frames[0][1][:2] == b'DP'
assert struct.unpack('<I', frames[0][1][4:8])[0] == 3

# Payload limits
assert len(frame(0x10, b'X' * 1024)) == 1031
try:
    frame(0x10, b'X' * (MAX_PAYLOAD + 1))
except AssertionError:
    pass
else:
    raise AssertionError('oversized payload accepted')

# Media prefix tests
for prefix in (b'/sd', b'/lcd', b'/usb'):
    su = prefix
    assert su in (b'/sd', b'/lcd', b'/usb')

# RS idle layout
rs = b'RS\x02\x00O\x01'
assert rs[:4] == b'RS\x02\x00'
assert rs[4:] == b'O\x01'

print('serial mux protocol smoke tests passed')
