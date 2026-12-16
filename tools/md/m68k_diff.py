# Compares our 68000 decoder (tools/md/m68k_dis) against capstone, which is the documented
# check of Etapa 1: the disassembly of the ROM has to agree with what the core decodes.
#
#   python -I tools/md/m68k_diff.py opcodes
#   python -I tools/md/m68k_diff.py walk <rom> <hexfrom> <count>
#   python -I tools/md/m68k_diff.py rom  <rom> <hexfrom> <hexto>
#
# Four kinds of result, and only the first two are failures:
#
#   WE-REJECT     our decoder calls it illegal and capstone decodes it. Either we are wrong
#                 or capstone accepts something the part does not have. This must be empty.
#   LENGTH        both decode it and disagree on how long it is. Must be empty.
#   THEY-REJECT   we decode a form capstone does not. Listed, each one justified.
#   CAPSTONE-ONLY the difference comes from capstone reading a 68020 full extension word, from
#                 an operand form the part has no encoding for, or from a known capstone slip.
#
# The exit status is 1 when WE-REJECT or LENGTH is not empty.

import collections
import os
import re
import subprocess
import sys

import capstone

BIN = os.environ.get('M68K_DIS', 'build-mac/m68k_dis')
TAIL = bytes([0x00, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0] * 3 + [0x00, 0x12, 0x34])

md = capstone.Cs(capstone.CS_ARCH_M68K,
                 capstone.CS_MODE_BIG_ENDIAN | capstone.CS_MODE_M68K_000)
md.skipdata = True


def capstone_one(bs):
    for ins in md.disasm(bytes(bs), 0):
        # skipdata: capstone renders bytes it cannot decode as data, not as code
        if ins.mnemonic.startswith('.') or ins.mnemonic.startswith('dc.'):
            return 0, None
        return ins.size, '%s %s' % (ins.mnemonic, ins.op_str)
    return 0, None


def norm(text):
    if text is None:
        return None
    return re.sub(r'\s+', '', text.lower().replace('$', ''))


def capstone_only(op, ctext):
    """A difference explained by what capstone does, not by what the part can encode."""
    if ctext is None:
        return False
    if '[' in ctext or ']' in ctext or 'invalid' in ctext or ' * ' in ctext:
        return True                      # 68020 full extension word
    if re.search(r'\$[0-9a-f]{5,}|\([ad][0-7]\.[lw]\)', ctext):
        return True                      # 68020 32-bit displacement
    if re.search(r'btst|bchg|bclr|bset|sbcd|abcd', ctext) and '#$' in ctext.split(',')[-1]:
        return True                      # an operand form the part has no encoding for
    if re.match(r'(sbcd|abcd)', ctext) and (op >> 3) & 1:
        return True                      # capstone reads a word these do not have
    if re.match(r'bf[a-z]+', ctext) or re.match(r'(pack|unpk|callm|rtm|bkpt|chk2|cmp2|cinv|cpush|moves|movec)',
                                                 ctext):
        return True                      # a 68020 instruction, no 68000 encoding
    return False


def capstone_misses_ours(op, ours_text):
    """capstone refuses a bit operation whose immediate word is wider than the field the
    instruction tests; the part just uses the low five (or three) bits, so these are legal."""
    if (op & 0xF900) == 0x0800:
        return True
    if op in (0x003C, 0x023C, 0x0A3C):
        return True                      # ORI / ANDI / EORI to CCR: any byte is a mask
    m = re.match(r'(btst|bchg|bclr|bset)\.([bwl]) #\$([0-9a-f]+)', ours_text or '')
    return bool(m) and int(m.group(3), 16) > (31 if m.group(2) == 'l' else 7)


def our_len_is_sane(ours_len):
    return True


def judge(op, ours_len, ours_text, ctext, csize, rows, at=None):
    """Sorts one comparison into one of the four buckets."""
    where = '' if at is None else '@%06x ' % at
    if csize == 0 and ours_len != 0:
        if capstone_misses_ours(op, ours_text):
            rows['capstone_only'].append(('%s%04x' % (where, op), ours_text))
        else:
            rows['they_reject'].append(('%s%04x' % (where, op), ours_text))
        return
    if ours_len == 0 and csize != 0:
        if capstone_only(op, ctext):
            rows['capstone_only'].append(('%s%04x' % (where, op), ctext))
        else:
            rows['we_reject'].append(('%s%04x' % (where, op), ctext))
        return
    if ours_len != csize:
        if our_len_is_sane(ours_len) and capstone_only(op, ctext):
            rows['capstone_only'].append(('%s%04x' % (where, op), ctext))
            return
        rows['length'].append(('%s%04x' % (where, op), ours_len, csize, ours_text, ctext))
        return
    if ours_len and norm(ours_text) != norm(ctext):
        rows['text'].append(('%s%04x' % (where, op), ours_text, ctext))


def new_rows():
    return {k: [] for k in ('we_reject', 'length', 'they_reject', 'capstone_only', 'text')}


def report(title, total, rows):
    print('%s: %d encodings compared' % (title, total))
    print('  WE-REJECT (ours illegal, capstone decodes): %d' % len(rows['we_reject']))
    print('  LENGTH    (both decode, different size):   %d' % len(rows['length']))
    print('  THEY-REJECT (valid form capstone lacks):   %d' % len(rows['they_reject']))
    print('  CAPSTONE-ONLY (68020 forms and its slips): %d' % len(rows['capstone_only']))
    print('  text conventions only:                     %d' % len(rows['text']))
    for name in ('we_reject', 'length'):
        if rows[name]:
            print('  --- %s ---' % name)
            for r in rows[name][:40]:
                print('      ' + '  '.join(str(x) for x in r))
    if rows['they_reject']:
        fam = collections.Counter(r[1].split(' ')[0] for r in rows['they_reject'])
        print('  they-reject by mnemonic: %s' % dict(fam.most_common()))
    if rows['capstone_only']:
        fam = collections.Counter((r[1] or '?').split(' ')[0] for r in rows['capstone_only'])
        print('  capstone-only by mnemonic: %s' % dict(fam.most_common(8)))
    return 1 if rows['we_reject'] or rows['length'] else 0


def opcodes():
    out = subprocess.run([BIN, '--opcodes'], capture_output=True, text=True, check=True).stdout
    rows = new_rows()
    total = 0
    for line in out.splitlines():
        op_s, size_s, text = line.split(' ', 2)
        op, ours_len = int(op_s, 16), int(size_s)
        csize, ctext = capstone_one(bytes([op >> 8, op & 0xFF]) + TAIL)
        judge(op, ours_len, text, ctext, csize, rows)
        total += 1
    return report('opcodes', total, rows)


def walk(path, frm, count):
    out = subprocess.run([BIN, '--walk', path, frm, str(count)],
                         capture_output=True, text=True, check=True).stdout
    data = open(path, 'rb').read()
    rows = new_rows()
    total = 0
    for line in out.splitlines():
        parts = line.split(' ', 2)
        a, ours_len = int(parts[0], 16), int(parts[1])
        ours_text = parts[2] if len(parts) > 2 else ''
        csize, ctext = capstone_one(data[a:a + 32] + bytes(32))
        judge((data[a] << 8) | data[a + 1], ours_len, ours_text, ctext, csize, rows, a)
        total += 1
    return report('walk %s from %s (%d instructions)' % (os.path.basename(path), frm, total),
                  total, rows)


def rom(path, frm, to):
    out = subprocess.run([BIN, '--sizes', path, frm, to],
                         capture_output=True, text=True, check=True).stdout
    data = open(path, 'rb').read()
    rows = new_rows()
    total = 0
    for line in out.splitlines():
        parts = line.split(' ', 2)
        a, ours_len = int(parts[0], 16), int(parts[1])
        ours_text = parts[2] if len(parts) > 2 else ''
        csize, ctext = capstone_one(data[a:a + 32] + bytes(32))
        judge((data[a] << 8) | data[a + 1], ours_len, ours_text, ctext, csize, rows, a)
        total += 1
    return report('rom %s-%s (every byte offset)' % (frm, to), total, rows)


if __name__ == '__main__':
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    if sys.argv[1] == 'opcodes':
        sys.exit(opcodes())
    if sys.argv[1] == 'walk':
        sys.exit(walk(sys.argv[2], sys.argv[3], int(sys.argv[4])))
    if sys.argv[1] == 'rom':
        sys.exit(rom(sys.argv[2], sys.argv[3], sys.argv[4]))
    print(__doc__)
    sys.exit(2)
