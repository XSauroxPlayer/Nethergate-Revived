r"""Translations of Nethergate: extracts the English text, checks the translations and builds the translated data.

    python tools/lang.py extract [--game game]          English units -> scratch/lang/en/<block>.tsv
    python tools/lang.py check   [--game game] [--lang it]   coverage and length check of lang/<lang>/*.tsv
    python tools/lang.py build   [--game game] [--lang it]   -> game/Data/<lang>/*.dat and game/lang/<lang>.lng
    python tools/lang.py keys    [--game game] [--lang it] [block]   report on the talk keys (lang/<lang>/talk.keys)

Where the text is (all ASCII in the original):
- Data/Roman.dat, Celt.dat, Shared.dat, Outdoor.dat: scenario files of the Exile engine, big-endian. Header 0xe42e
  bytes (town sizes at +6, town_data_size[50][5] at +0xce, out_data_size[100][2] at +0x89e, scenario string lengths
  [300] at +0xe146), then 0xbf40 bytes of names (400 items of 0x54 bytes: full name at +0x12, 30 bytes, short name
  at +0x30, 20 bytes; 256 monster names and 512 terrain names of 20 bytes), the 300 scenario strings, the outdoor
  sections (record 0x2344 with the lengths of its 120 strings at +0x1d54, then the strings) and the towns (record
  0x2bb0 with the lengths of its 140 strings at +0x6a8, terrain 0x4000 / 0x2400 / 0x1000 by town size, the strings,
  talk record 0x5f0 with the lengths of its 170 strings at +0, the strings). town_data_size = record + terrain,
  strings 0-59, strings 60-139, talk record + talk strings 0-79, talk strings 80-169. A string length is one byte:
  255 at most (the game also keeps them in 256-byte slots).
- Nethergate.exe: string table (LoadStringA into 256 bytes), dialog templates (the game reads the item texts with
  GetDlgItemTextA into 256 bytes), the menu, and the strings of .data that the code or a pointer table uses (found
  through the relocation table: every absolute address in the exe has an entry there). The DLL points those
  references at the translation; the most bytes allowed are 1.6 times the English text (the game copies some into
  buffers of unknown size).

A unit is one distinct English text (key: the first 10 hex digits of its SHA-1); the same text gets the same
translation everywhere. Leading and trailing spaces are kept from the original (area names are padded with spaces).
extract writes the units by block (where the text appears first), one per line: key, the most bytes allowed, the
English text. A translation file lang/<lang>/<block>.tsv has lines "key<TAB>translation" (lines starting with #
are comments). Translations are written in Windows-1252; printf conversions (%d, %s ...) must stay the same.

Talk keys: a talk record has 60 nodes of 22 bytes from +0xc8 (personality, -1 = unused; two 4-letter keys at +6 and
+10, "xxxx" = none). The game lights up every word of 4 or more letters in a reply whose first 4 letters (lowercased)
are a key of the town, and "Ask about" compares the first 4 letters typed. So the keys follow the language of the
text: lang/<lang>/talk.keys has lines "english<TAB>translated" for every town and "block english<TAB>translated" for
one town (block as in the units, e.g. roman_t28). "purc" and "sell" are the Buy and Sell buttons: never translated.
The keys command shows, by town, which keys light up a word in the English and in the translated replies.

Typed riddle answers: the exe compares them with English words (FUN_0044d590: shield, helm, glove, bone, none,
exile, raven, gryphon, smile...). lang/<lang>/answers.txt has lines "start<TAB>english": build writes them to the
.lng as A<start>\t<english>, and the DLL replaces a typed answer beginning with <start> by <english>.
"""
import argparse
import hashlib
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCEN_FILES = ['Roman', 'Celt', 'Shared', 'Outdoor']
HEADER, NAMES = 0xe42e, 0xbf40
TERRAIN = {0: 0x4000, 1: 0x2400, 2: 0x1000}
OUT_REC, TOWN_REC, TALK_REC = 0x2344, 0x2bb0, 0x5f0
ENC = 'cp1252'

# editor placeholders the game never shows
SKIP = re.compile(r'^(Unused( .*)?|Rectangle \d+|Comment( \d+)?|Area name|Scen name|Who wrote \d ?|Contact info|'
                  r'Begin journal strs|End journal strs|\*+.*|End of special strs|From here on, reserved for future use|'
                  r'Null|Place Holder|First part of response.*|Second part of response.*)$')
DIALOG_CODE = re.compile(r'^(\d+_\d+|\*)?$')        # dialog items whose text is an item code, e.g. 1_63
PRINTF = re.compile(r'%[-+ #0]*\d*(?:\.\d+)?[hl]?[diouxXcsfeEgG%]')


def key_of(text):
    return hashlib.sha1(text.encode(ENC)).hexdigest()[:10]


def split_pad(raw):
    """-> (leading spaces, core, trailing spaces)"""
    core = raw.strip(' ')
    lead = raw[:len(raw) - len(raw.lstrip(' '))]
    return lead, core, raw[len(lead) + len(core):]


# ------------------------------------------------------------------ scenario files

class Scenario:
    """A scenario file split into its parts; the strings can be replaced and the file rebuilt."""

    def __init__(self, data):
        self.d = data
        h = data[:HEADER]
        self.town_size = h[6:56]
        self.town_data = [list(struct.unpack_from('>5h', h, 0xce + i * 10)) for i in range(50)]
        self.out_data = [list(struct.unpack_from('>2h', h, 0x89e + i * 4)) for i in range(100)]
        p = HEADER + NAMES
        self.scen = self._strings(p, h[0xe146:0xe146 + 300])
        p += sum(len(s) for s in self.scen)
        self.outs = []
        for a, b in self.out_data:
            rec = data[p:p + a]
            strs = self._strings(p + a, rec[0x1d54:0x1d54 + 120]) if a else []
            if a and sum(map(len, strs)) != b:
                raise ValueError('outdoor section sizes do not match')
            self.outs.append((rec, strs))
            p += a + b
        self.towns = []
        for t in range(50):
            if not sum(self.town_data[t]):
                self.towns.append(None)
                continue
            q = p
            rec = data[q:q + TOWN_REC]
            q += TOWN_REC
            ter = data[q:q + TERRAIN[self.town_size[t]]]
            q += len(ter)
            strs = self._strings(q, rec[0x6a8:0x6a8 + 140])
            q += sum(map(len, strs))
            talk = data[q:q + TALK_REC]
            q += TALK_REC
            tstrs = self._strings(q, talk[:170])
            q += sum(map(len, tstrs))
            if q - p != sum(self.town_data[t]):
                raise ValueError(f'town {t}: sizes do not match')
            self.towns.append([rec, ter, strs, talk, tstrs])
            p = q
        if p != len(data):
            raise ValueError('unexpected data at the end')

    def _strings(self, p, lengths):
        out = []
        for n in lengths:
            out.append(self.d[p:p + n])
            p += n
        return out

    def names(self):
        """-> [(where, offset in the file, field size)] of the fixed-size names"""
        b = HEADER
        out = []
        for i in range(400):
            out.append((f'item {i} full name', b + i * 0x54 + 0x12, 30))
            out.append((f'item {i} name', b + i * 0x54 + 0x30, 20))
        for i in range(256):
            out.append((f'monster {i}', b + 0x8340 + i * 20, 20))
        for i in range(512):
            out.append((f'terrain {i}', b + 0x9740 + i * 20, 20))
        return out

    def units(self):
        """-> [(block, where, raw bytes, max bytes)] of every text in file order"""
        out = []
        for where, off, size in self.names():
            raw = self.d[off:off + size].split(b'\0')[0]
            out.append(('names', where, raw, size - 1))
        for i, s in enumerate(self.scen):
            out.append(('scen', f'scenario string {i}', s, 255))
        for o, (rec, strs) in enumerate(self.outs):
            for i, s in enumerate(strs):
                out.append((f'o{o:02d}', f'outdoor {o} string {i}', s, 255))
        for t, town in enumerate(self.towns):
            if town:
                for i, s in enumerate(town[2]):
                    out.append((f't{t:02d}', f'town {t} string {i}', s, 255))
                for i, s in enumerate(town[4]):
                    out.append((f't{t:02d}', f'town {t} talk {i}', s, 255))
        return out

    @staticmethod
    def talk_keys(talk):
        """-> [(offset in the talk record, key bytes)] of the used talk keys"""
        out = []
        for i in range(60):
            o = 0xc8 + 22 * i
            if struct.unpack_from('>h', talk, o)[0] == -1:
                continue
            for q in (o + 6, o + 10):
                if talk[q:q + 4] != b'xxxx':
                    out.append((q, bytes(talk[q:q + 4])))
        return out

    def build(self, tr, keys=lambda t: {}):
        """tr(raw bytes, max bytes) -> new raw bytes; keys(town) -> {english key: new key}. Returns the rebuilt
        file."""
        d = bytearray(self.d[:HEADER + NAMES])
        for where, off, size in self.names():
            raw = bytes(d[off:off + size]).split(b'\0')[0]
            new = tr(raw, size - 1)
            if new != raw:                      # (the bytes after the end of a name are not always zero)
                d[off:off + size] = new + b'\0' * (size - len(new))
        scen = [tr(s, 255) for s in self.scen]
        d[0xe146:0xe146 + 300] = bytes(map(len, scen))
        for s in scen:
            d += s
        for o, (rec, strs) in enumerate(self.outs):
            if not rec:
                continue
            strs = [tr(s, 255) for s in strs]
            rec = bytearray(rec)
            rec[0x1d54:0x1d54 + 120] = bytes(map(len, strs))
            d += rec + b''.join(strs)
            struct.pack_into('>2h', d, 0x89e + o * 4, len(rec), sum(map(len, strs)))
        for t, town in enumerate(self.towns):
            if not town:
                continue
            rec, ter, strs, talk, tstrs = town
            strs = [tr(s, 255) for s in strs]
            tstrs = [tr(s, 255) for s in tstrs]
            rec, talk = bytearray(rec), bytearray(talk)
            km = keys(t)
            for q, k in self.talk_keys(talk):
                if k in km:
                    talk[q:q + 4] = km[k]
            rec[0x6a8:0x6a8 + 140] = bytes(map(len, strs))
            talk[:170] = bytes(map(len, tstrs))
            d += rec + ter + b''.join(strs) + talk + b''.join(tstrs)
            sizes = (len(rec) + len(ter), sum(map(len, strs[:60])), sum(map(len, strs[60:])),
                     len(talk) + sum(map(len, tstrs[:80])), sum(map(len, tstrs[80:])))
            if max(sizes) > 0x7fff:
                raise ValueError(f'town {t}: a part is over 32767 bytes')
            struct.pack_into('>5h', d, 0xce + t * 10, *sizes)
        return bytes(d)


# ------------------------------------------------------------------ exe resources

# .data strings that are names, not text: never translated
EXE_INTERNAL = re.compile(r'^(Arial.*|Times New Roman|MS Sans Serif|Courier.*|Geneva|Nethergate( Dialogs?| Map)?|'
                          r'.*\.(dat|sav|hlp|HLP|exe|dll|DLL|bmp|wav|txt|ini)|[A-Z0-9_$]+|'
                          r'rb|wb|purc|sell|ddd|edit|scrollbar|sav|%s\+Data\+|Nethergate Save Files.*|'  # file modes,
                          r'RSTUVWXY.*|lnjbsr.*|Debug: .*|-?Inf|NaN|W4vC|MW Win32 Runtime|'  # classes, a filter, keys
                          r'Could not get thread local data|Unhandled Exception|'  # C library
                          r'(Sun|Mon|Tues|Wednes|Thurs|Fri|Satur)day|January|February|March|April|May|June|July|'
                          r'August|September|October|November|December|'
                          r'(runtime|R60\d\d|Microsoft Visual|Program:|<program name|Runtime Error|DOMAIN|SING|TLOSS)'
                          r'.*)$', re.S)


# The talk window's buttons (FUN_00437f50): 9 entries of 32 bytes, label[16] and its RECT. The game draws the labels
# (0x4383b2), hit-tests the rects (0x411e6a) and turns the first 4 letters of Look/Name/Job into talk keys
# (0x4120c7), so the table is never redirected: the DLL draws the B lines of the .lng and lays the rects out again.
TALK_BUTTONS = 0x4cd000


def talk_buttons(exe):
    """-> the 9 labels of the talk window's buttons"""
    import pefile
    pe = pefile.PE(str(exe))
    img = pe.get_memory_mapped_image()
    p = TALK_BUTTONS - pe.OPTIONAL_HEADER.ImageBase
    return [img[p + i * 32:p + i * 32 + 16].split(b'\0')[0].decode(ENC) for i in range(9)]


def exe_data_strings(exe):
    """-> [(address, text, [addresses of the 4-byte references])] of the .data strings used by the exe"""
    import pefile
    pe = pefile.PE(str(exe))
    base, img = pe.OPTIONAL_HEADER.ImageBase, pe.get_memory_mapped_image()
    sec = next(x for x in pe.sections if x.Name.rstrip(b'\0') == b'.data')
    lo, size = base + sec.VirtualAddress, sec.Misc_VirtualSize
    blob = img[lo - base:lo - base + size]
    strs = {lo + m.start(): m.group()[:-1].decode(ENC) for m in re.finditer(rb'[\x20-\x7e]{2,}\x00', blob)}
    refs = {}
    for block in pe.DIRECTORY_ENTRY_BASERELOC:
        for e in block.entries:
            if e.type == 3:                     # IMAGE_REL_BASED_HIGHLOW
                v = struct.unpack_from('<I', img, e.rva)[0]
                if v in strs:
                    refs.setdefault(v, []).append(base + e.rva)
    return [(a, strs[a], refs[a]) for a in sorted(refs) if re.search('[A-Za-z]{2}', strs[a])
            and not EXE_INTERNAL.match(strs[a].strip()) and not TALK_BUTTONS <= a < TALK_BUTTONS + 9 * 32]


def exe_units(exe):
    import pefile
    pe = pefile.PE(str(exe))
    out = []

    def leaves(type_id):
        for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
            if t.struct.Id == type_id:
                for e in t.directory.entries:
                    l = e.directory.entries[0]
                    yield e.struct.Id, pe.get_data(l.data.struct.OffsetToData, l.data.struct.Size)

    for mid, data in leaves(4):                 # menu
        p = 4
        while p < len(data):
            flags = struct.unpack_from('<H', data, p)[0]
            p += 2
            cid = None
            if not flags & 0x10:
                cid = struct.unpack_from('<H', data, p)[0]
                p += 2
            e = p
            while struct.unpack_from('<H', data, e)[0]:
                e += 2
            text = data[p:e].decode('utf-16-le')
            p = e + 2
            if text:
                label, _, accel = text.partition('\t')
                out.append(('ui_menu', f'menu {cid if cid is not None else "popup"}{" (" + accel + ")" if accel else ""}',
                            label.encode(ENC), 63))
    for did, data in sorted(leaves(5)):         # dialogs
        for item, text in dialog_items(data):
            if not DIALOG_CODE.match(text):
                out.append(('ui_dialogs', f'dialog {did} item {item}', text.encode(ENC), 255))
    strs = {}
    for bid, data in leaves(6):                 # string table
        p = 0
        for i in range(16):
            n = struct.unpack_from('<H', data, p)[0]
            p += 2
            strs[(bid - 1) * 16 + i] = data[p:p + 2 * n].decode('utf-16-le')
            p += 2 * n
    for sid in sorted(strs):
        if strs[sid]:
            out.append((f'ui_str{sid // 1000:02d}', f'string {sid}', strs[sid].encode(ENC), 255))
    for i, text in enumerate(talk_buttons(exe)):
        out.append(('ui_exe', f'talk button {i}', text.encode(ENC), 15))
    for addr, text, _ in exe_data_strings(exe):
        n = len(text.strip(' '))
        out.append(('ui_exe', f'exe 0x{addr:x}', text.encode(ENC), min(255, max(n + 8, n * 8 // 5)) + len(text) - n))
    return out


def dialog_items(data):
    """-> [(item id, text)] of a DLGTEMPLATE"""
    style, _, n = struct.unpack_from('<IIH', data, 0)
    p = 18

    def sz(p):
        if struct.unpack_from('<H', data, p)[0] == 0xffff:
            return p + 4, ''
        e = p
        while struct.unpack_from('<H', data, e)[0]:
            e += 2
        return e + 2, data[p:e].decode('utf-16-le')

    p, _ = sz(p)
    p, _ = sz(p)
    p, _ = sz(p)
    if style & 0x40:                            # DS_SETFONT
        p, _ = sz(p + 2)
    items = []
    for _ in range(n):
        p = (p + 3) & ~3
        item = struct.unpack_from('<H', data, p + 16)[0]
        p, _ = sz(p + 18)
        p, text = sz(p)
        p += 2 + struct.unpack_from('<H', data, p)[0]
        items.append((item, text))
    return items


# ------------------------------------------------------------------ help pages

HELP_P = re.compile(r'(<p[^>]*>)(.*?)(</p>)', re.S)
HELP_PAD = re.compile(r'((?:<[^>]+>|&emsp;|\s)*)(.*?)((?:<[^>]+>|\s)*)', re.S)
HELP_TAG = re.compile(r'<[^>]+>')
HELP_SLOT = re.compile(r'\{(\d+)\}')
HELP_LIMIT = 100000


def help_pages(game):
    """-> [(block, path)] of the help pages made by hlp2html (index.html, topic_N.html)"""
    pages = []
    for f in (game / 'help').glob('*.html'):
        m = re.fullmatch(r'topic_(\d+)\.html', f.name)
        if m or f.name == 'index.html':
            pages.append((f'help_t{int(m[1]) if m else 0:02}', f))
    return sorted(pages)


def help_paragraphs(html):
    """-> [(match of the <p>, lead, core, tags, trail)] for the paragraphs of <main> with text: the core has {n} in
    place of its n-th tag; the leading and trailing tags, spaces and &emsp; stay as they are"""
    main = html.index('<main>')
    out = []
    for m in HELP_P.finditer(html, main):
        lead, core, trail = HELP_PAD.fullmatch(m[2]).groups()
        if not re.search('[A-Za-z]', HELP_TAG.sub('', core)):
            continue
        tags = HELP_TAG.findall(core)
        n = iter(range(len(tags)))
        out.append((m, lead, HELP_TAG.sub(lambda _: '{%d}' % next(n), core), tags, trail))
    return out


def help_titles(html):
    """-> the titles of the navigation (Nethergate Help, the topic names)"""
    nav = html[html.index('<nav>'):html.index('</nav>')]
    return re.findall(r'<b>(.*?)</b>', nav) + re.findall(r'<a href="[^"]+">(.*?)</a>', nav)


def help_units(game):
    """-> [(block, where, core)] of the help pages"""
    units = []
    for block, f in help_pages(game):
        html = f.read_text(encoding='utf-8')
        if block == 'help_t00':
            units += [(block, 'help title', t) for t in help_titles(html)]
        units += [(block, f'help {f.name}', core) for _, _, core, _, _ in help_paragraphs(html)]
    return units


def build_help(game, lang, text):
    """translated pages -> help/<lang>/ (pictures from the English folder); nothing when no help unit is translated"""
    pages = help_pages(game)
    if not any(key_of(c) in text for _, _, c in help_units(game)):
        return 0
    out = game / 'help' / lang
    out.mkdir(parents=True, exist_ok=True)
    done = 0
    for _, f in pages:
        html = f.read_text(encoding='utf-8')
        parts, last = [], 0
        for m, lead, core, tags, trail in help_paragraphs(html):
            t = text.get(key_of(core))
            if t is None:
                continue
            done += 1
            body = HELP_SLOT.sub(lambda s: tags[int(s[1])], t)
            parts += [html[last:m.start(2)], lead, body, trail]
            last = m.end(2)
        html = ''.join(parts) + html[last:]
        nav_start, nav_end = html.index('<nav>'), html.index('</nav>')
        nav = html[nav_start:nav_end]
        for t in help_titles(html):
            if key_of(t) in text:
                nav = nav.replace(f'>{t}<', f'>{text[key_of(t)]}<')
        html = html[:nav_start] + nav + html[nav_end:]
        html = re.sub(r'<title>(.*?): (.*?)</title>',
                      lambda m: '<title>' + ': '.join(text.get(key_of(t), t) for t in m.groups()) + '</title>', html, 1)
        html = html.replace('<html lang="en">', f'<html lang="{lang}">').replace('src="picture_', 'src="../picture_')
        (out / f.name).write_text(html, encoding='utf-8', newline='\n')
    return done


# ------------------------------------------------------------------ units and translations

def all_units(game):
    """-> {block: [(key, max bytes, core text, [where])]} in order, each distinct text once"""
    seen, blocks = {}, {}
    sources = [('', u) for u in exe_units(game / 'Nethergate.exe')]
    for f in SCEN_FILES:
        sources += [(f.lower() + '_', u) for u in Scenario((game / 'Data' / f'{f}.dat').read_bytes()).units()]
    for prefix, (block, where, raw, limit) in sources:
        core = split_pad(raw.decode(ENC))[1]
        if not core or SKIP.match(core) or not re.search('[A-Za-z]', core):
            continue
        k = key_of(core)
        if k in seen:
            unit = seen[k]
            unit[1] = min(unit[1], limit - (len(raw) - len(raw.strip(b' '))))
            unit[3].append(prefix + where)
            continue
        unit = [k, limit - (len(raw) - len(raw.strip(b' '))), core, [prefix + where]]
        seen[k] = unit
        blocks.setdefault(prefix + block, []).append(unit)
    if (game / 'help').is_dir():
        for block, where, core in help_units(game):
            k = key_of(core)
            if k in seen:
                seen[k][3].append(where)
            else:
                seen[k] = [k, HELP_LIMIT, core, [where]]
                blocks.setdefault(block, []).append(seen[k])
    return blocks


def load_translations(lang):
    tr = {}
    for f in sorted((ROOT / 'lang' / lang).glob('*.tsv')) + sorted((ROOT / 'lang' / lang / 'help').glob('*.tsv')):
        for n, line in enumerate(f.read_text(encoding='utf-8').splitlines(), 1):
            if not line.strip() or line.startswith('#'):
                continue
            k, sep, text = line.partition('\t')
            if not sep or not re.fullmatch('[0-9a-f]{10}', k):
                sys.exit(f'{f.name}:{n}: expected "key<TAB>translation"')
            if k in tr:
                sys.exit(f'{f.name}:{n}: {k} translated twice')
            tr[k] = (text, f'{f.name}:{n}')
    return tr


FIXED_KEYS = {b'purc', b'sell'}          # the Buy and Sell buttons ask for these


def load_keys(lang):
    """-> {block or '': {english key: translated key}} from lang/<lang>/talk.keys"""
    f = ROOT / 'lang' / lang / 'talk.keys'
    out = {}
    if not f.exists():
        return out
    for n, line in enumerate(f.read_text(encoding='utf-8').splitlines(), 1):
        if not line.strip() or line.startswith('#'):
            continue
        left, sep, new = line.partition('\t')
        block, _, en = left.rpartition(' ')
        if not sep or not re.fullmatch('[a-z0-9]{4}', new) or not re.fullmatch('[a-z0-9 ]{4}', en) \
                or en.encode() in FIXED_KEYS:
            sys.exit(f'talk.keys:{n}: expected "[block ]english<TAB>key", 4 letters or digits each')
        out.setdefault(block, {})[en.encode()] = new.encode()
    return out


def lit_words(text, apostrophe=True):
    """-> {first 4 letters, lowercased} of the words of a reply the game can light up (FUN_00437fe0 in v1.0.2
    build: letters 'A'-'z', digits and, unless patched, the apostrophe make up a word; 4 characters at least)"""
    word = "[0-9A-z']" if apostrophe else '[0-9A-z]'
    return {w[:4].lower() for w in re.findall(f'{word}{{4,}}', text)}


def town_keys(game, lang):
    """-> [(block, town, {english key: translated key}, english replies, translated replies)] for every town"""
    km = load_keys(lang)
    text = {k: v[0] for k, v in load_translations(lang).items()}
    out = []
    for f in SCEN_FILES:
        sc = Scenario((game / 'Data' / f'{f}.dat').read_bytes())
        for t, town in enumerate(sc.towns):
            if not town:
                continue
            block = f'{f.lower()}_t{t:02d}'
            used = {k for _, k in sc.talk_keys(town[3])} - FIXED_KEYS
            m = {k: km.get(block, {}).get(k) or km.get('', {}).get(k) for k in used}  # None: not translated
            en = [split_pad(s.decode(ENC))[1] for s in town[4]]
            it = [text.get(key_of(e), e) for e in en]
            node, pers = {}, {}                 # key -> reply of its first node (talk string 40 + 2 * node);
            for q, k in sc.talk_keys(town[3]):  # key -> {(person, node)}
                n = (q - 0xc8) // 22
                node.setdefault(k, it[40 + 2 * n])
                pers.setdefault(k, set()).add((struct.unpack_from('>h', town[3], 0xc8 + 22 * n)[0], n))
            out.append((block, t, m, en, it, node, pers))
    return out


def cmd_keys(game, lang, only=None, show_all=False, context=False):
    """Report by town. An untranslated key stays as it is (names: Sylak lights up "syla" in every language).
    DARK: the key lights up a word of the English replies but none of the translated ones. CLASH: two keys of
    different nodes of one person became the same (the first node would answer both). hidden: no English reply lights it up (only "Ask about" reaches it, or another town's
    reply names it)."""
    def clash(a, b):                            # same person (-2: every person), different nodes
        pa, pb = {p for p, _ in a}, {p for p, _ in b}
        return bool(pa & pb) or -2 in pa | pb

    problems = 0
    for block, t, m, en, it, node, pers in town_keys(game, lang):
        if only and not block.startswith(only) or not m:
            continue
        en_lit = set().union(*(lit_words(e) for e in en))
        it_lit = set().union(*(lit_words(i, apostrophe=False) for i in it))
        eff = {k: (v or k) for k, v in m.items()}
        rows = []
        for k, new in sorted(eff.items()):
            ek, nk = k.decode(), new.decode()
            flag = ''
            if any(o != k and eff[o] == new and pers[o] != pers[k] and clash(pers[o], pers[k]) for o in eff):
                flag = 'CLASH'                  # the game looks for the key among the nodes of the person talking
            elif ek in en_lit and nk not in it_lit:
                flag = 'DARK'
            elif ek not in en_lit:
                flag = 'hidden'
            if flag in ('CLASH', 'DARK'):
                problems += 1
            if flag or show_all:
                words = sorted({w for e in en for w in re.findall("[0-9A-z']{4,}", e) if w[:4].lower() == ek})[:4]
                rows.append(f'  {ek} -> {nk}  {flag:7} {" ".join(words)}')
                if flag in ('DARK', 'CLASH') and context:   # what the key leads to; replies that had the word lit
                    lit = [lit_words(i, apostrophe=False) for e, i in zip(en, it) if ek in lit_words(e)]
                    taken = set(eff.values()) - {new}
                    count = {w: sum(w in x for x in lit) for w in set().union(*lit) if w.encode() not in taken}
                    best = sorted(count, key=lambda w: (-count[w], w))[:8]
                    rows.append(f'      ? {len(lit)} replies: ' + ' '.join(f'{w}{count[w]}' for w in best))
                    rows.append(f'      > {node[k][:110]}')
                    for e, i in [(e, i) for e, i in zip(en, it) if ek in lit_words(e)][:2]:
                        rows.append(f'      | {i[:150]}')
        if rows:
            print(f'{block}:')
            print('\n'.join(rows))
    print(f'{problems} keys to fix (DARK or CLASH)')


def check(game, lang, quiet=False):
    blocks = all_units(game)
    units = {u[0]: u for b in blocks.values() for u in b}
    tr = load_translations(lang)
    errors = 0
    for k, (text, where) in tr.items():
        u = units.get(k)
        if not u:
            print(f'{where}: {k} is not an English text of this build')
            errors += 1
            continue
        try:
            n = len(text.encode(ENC))
        except UnicodeEncodeError as e:
            print(f'{where}: character not in Windows-1252: {e.object[e.start:e.end]!r}')
            errors += 1
            continue
        if n > u[1]:
            print(f'{where}: {n} bytes, at most {u[1]} ({u[3][0]})')
            errors += 1
        if u[1] == HELP_LIMIT and (sorted(HELP_SLOT.findall(text)) != sorted(HELP_SLOT.findall(u[2])) or '<' in text):
            print(f'{where}: the help placeholders {{n}} must stay the same, without new tags')
            errors += 1
        elif sorted(PRINTF.findall(text)) != sorted(PRINTF.findall(u[2])):
            print(f'{where}: printf conversions differ: {PRINTF.findall(u[2])} -> {PRINTF.findall(text)}')
            errors += 1
    if not quiet:
        for b, us in blocks.items():
            done = sum(1 for u in us if u[0] in tr)
            words = sum(len(u[2].split()) for u in us)
            print(f'{b:20} {done:5}/{len(us):<5} units  {words:7} words  {"done" if done == len(us) else ""}')
        total = sum(len(us) for us in blocks.values())
        print(f'translated {len(tr)} of {total} units, {errors} errors')
    return blocks, tr, errors


def cmd_extract(game):
    out = ROOT / 'scratch' / 'lang' / 'en'
    out.mkdir(parents=True, exist_ok=True)
    for b, us in all_units(game).items():
        with open(out / f'{b}.tsv', 'w', encoding='utf-8', newline='\n') as f:
            for k, limit, text, where in us:
                f.write(f'# {where[0]}{" (+" + str(len(where) - 1) + ")" if len(where) > 1 else ""}\n{k}\t{limit}\t{text}\n')
    print('written to', out)


def cmd_build(game, lang):
    blocks, tr, errors = check(game, lang, quiet=True)
    if errors:
        sys.exit(f'{errors} errors: nothing built')
    text = {k: v[0] for k, v in tr.items()}

    def translate(raw, limit):
        lead, core, trail = split_pad(raw.decode(ENC))
        t = text.get(key_of(core)) if core else None
        if t is None:
            return raw
        new = (lead + t + trail).encode(ENC)
        if len(new) > limit:                    # padding: keep what fits
            new = (lead + t).encode(ENC)[:limit]
        return new

    out = game / 'Data' / lang
    out.mkdir(parents=True, exist_ok=True)
    for f in SCEN_FILES:
        src = (game / 'Data' / f'{f}.dat').read_bytes()
        sc = Scenario(src)
        blocks_keys = {t: m for b, t, m, *_ in town_keys(game, lang) if b.startswith(f.lower() + '_')}
        new = sc.build(translate, lambda t: {k: v for k, v in blocks_keys.get(t, {}).items() if v})
        Scenario(new)                           # parses again: sizes consistent
        (out / f'{f}.dat').write_bytes(new)
    # UI strings for the DLL: S<string id>, D<dialog>.<item>, M<menu command>, P<popup>, X<address> with references,
    # B<talk button>
    data = {a: (t, r) for a, t, r in exe_data_strings(game / 'Nethergate.exe')}
    lines = []
    for b, us in blocks.items():
        for k, limit, core, where in us:
            if k not in text:
                continue
            for w in where:
                m = re.fullmatch(r'string (\d+)', w) or re.fullmatch(r'dialog (\d+) item (\d+)', w) \
                    or re.fullmatch(r'menu (\d+|popup)(?: \((.*)\))?', w) or re.fullmatch(r'exe 0x([0-9a-f]+)', w) \
                    or re.fullmatch(r'talk button (\d)', w)
                if not m:
                    continue
                if w.startswith('talk'):
                    lines.append(f'B{m[1]}\t{text[k]}')
                elif w.startswith('exe'):
                    raw, refs = data[int(m[1], 16)]
                    lead, _, trail = split_pad(raw)
                    lines.append(f'X{m[1]}\t{lead}{text[k]}{trail}\t' + ','.join(f'{r:x}' for r in refs))
                elif w.startswith('string'):
                    lines.append(f'S{m[1]}\t{text[k]}')
                elif w.startswith('dialog'):
                    lines.append(f'D{m[1]}.{m[2]}\t{text[k]}')
                elif m[1] == 'popup':
                    lines.append(f'P{core}\t{text[k]}')
                else:
                    lines.append(f'M{m[1]}\t{text[k]}' + (f'\t{m[2]}' if m[2] else ''))
    # typed riddle answers: A<start of the translated answer>\t<English word the exe expects>
    answers = ROOT / 'lang' / lang / 'answers.txt'
    if answers.exists():
        for n, line in enumerate(answers.read_text(encoding='utf-8').splitlines(), 1):
            if not line.strip() or line.startswith('#'):
                continue
            typed, _, english = line.partition('\t')
            if not re.fullmatch(r'[a-z0-9]{1,15}', typed) or not re.fullmatch(r'[a-z0-9]{1,15}', english):
                sys.exit(f'answers.txt:{n}: expected "typed<TAB>english", lowercase letters or digits')
            lines.append(f'A{typed}\t{english}')
    (game / 'lang').mkdir(exist_ok=True)
    (game / 'lang' / f'{lang}.lng').write_bytes(('\r\n'.join(lines) + '\r\n').encode(ENC))
    pages = build_help(game, lang, text)
    print(f'built {out} and lang/{lang}.lng ({len(lines)} UI texts, {len(text)} units, {pages} help paragraphs)')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('command', choices=['extract', 'check', 'build', 'keys'])
    ap.add_argument('block', nargs='?', help='keys: only the towns whose block starts with this')
    ap.add_argument('--all', action='store_true', help='keys: every key, not only those to look at')
    ap.add_argument('--context', action='store_true', help='keys: show the translated replies of the DARK keys')
    ap.add_argument('--game', type=Path, default=ROOT / 'game')
    ap.add_argument('--lang', default='it')
    a = ap.parse_args()
    if a.command == 'extract':
        cmd_extract(a.game)
    elif a.command == 'check':
        if check(a.game, a.lang)[2]:
            sys.exit(1)
    elif a.command == 'keys':
        cmd_keys(a.game, a.lang, a.block, a.all, a.context)
    else:
        cmd_build(a.game, a.lang)


if __name__ == '__main__':
    main()
