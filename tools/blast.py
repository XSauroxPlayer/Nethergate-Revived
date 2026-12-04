"""PKWARE Data Compression Library 'explode' (port of zlib contrib/blast.c)."""

MAXBITS = 13
LITLEN = [11, 124, 8, 7, 28, 7, 188, 13, 76, 4, 10, 8, 12, 10, 12, 10, 8, 23, 8,
          9, 7, 6, 7, 8, 7, 6, 55, 8, 23, 24, 12, 11, 7, 9, 11, 12, 6, 7, 22, 5,
          7, 24, 6, 11, 9, 6, 7, 22, 7, 11, 38, 7, 9, 8, 25, 11, 8, 11, 9, 12,
          8, 12, 5, 38, 5, 38, 5, 11, 7, 5, 6, 21, 6, 10, 53, 8, 7, 24, 10, 27,
          44, 253, 253, 253, 252, 252, 252, 13, 12, 45, 12, 45, 12, 61, 12, 45,
          44, 173]
LENLEN = [2, 35, 36, 53, 38, 23]
DISTLEN = [2, 20, 53, 230, 247, 151, 248]
BASE = [3, 2, 4, 5, 6, 7, 8, 9, 10, 12, 16, 24, 40, 72, 136, 264]
EXTRA = [0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8]


def _construct(rep):
    lengths = []
    for b in rep:
        lengths += [b & 15] * ((b >> 4) + 1)
    # canonical code table: dict (len, code) -> symbol, codes as read with inverted bits
    count = [0] * (MAXBITS + 1)
    for l in lengths:
        count[l] += 1
    offs = [0] * (MAXBITS + 1)
    for l in range(1, MAXBITS):
        offs[l + 1] = offs[l] + count[l]
    symbol = [0] * len(lengths)
    for s, l in enumerate(lengths):
        if l:
            symbol[offs[l]] = s
            offs[l] += 1
    table = {}
    code = first = index = 0
    for l in range(1, MAXBITS + 1):
        for i in range(count[l]):
            table[(l, first + i)] = symbol[index + i]
        index += count[l]
        first = (first + count[l]) << 1
    return table


LIT, LEN, DIST = _construct(LITLEN), _construct(LENLEN), _construct(DISTLEN)


class _Reader:
    __slots__ = ("data", "pos", "buf", "cnt")

    def __init__(self, data, pos=0):
        self.data, self.pos, self.buf, self.cnt = data, pos, 0, 0

    def bits(self, need):
        buf, cnt = self.buf, self.cnt
        while cnt < need:
            buf |= self.data[self.pos] << cnt
            self.pos += 1
            cnt += 8
        self.buf, self.cnt = buf >> need, cnt - need
        return buf & ((1 << need) - 1)

    def decode(self, table):
        code = 0
        for l in range(1, MAXBITS + 1):
            code |= self.bits(1) ^ 1
            s = table.get((l, code))
            if s is not None:
                return s
            code <<= 1
        raise ValueError("bad huffman code")


def explode(data, pos=0):
    """Return (output bytes, input position after the end code)."""
    r = _Reader(data, pos)
    lit = r.bits(8)
    dictbits = r.bits(8)
    if lit > 1 or not 4 <= dictbits <= 6:
        raise ValueError("not a PKWARE DCL stream")
    out = bytearray()
    while True:
        if r.bits(1):
            sym = r.decode(LEN)
            length = BASE[sym] + r.bits(EXTRA[sym])
            if length == 519:
                break
            sh = 2 if length == 2 else dictbits
            dist = (r.decode(DIST) << sh) + r.bits(sh) + 1
            if dist > len(out):
                raise ValueError("distance too far back")
            start = len(out) - dist
            if dist >= length:
                out += out[start:start + length]
            else:
                for i in range(length):
                    out.append(out[start + i])
        else:
            out.append(r.decode(LIT) if lit else r.bits(8))
    return bytes(out), r.pos
