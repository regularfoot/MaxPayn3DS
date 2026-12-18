"""Recognize compatible Max Payne XBEs without executing arbitrary disc code."""
from hashlib import sha256
import struct

# The constructor and its pair-building helper have identical machine code on
# both discs after removing the linker-dependent operands below. The tree
# functions are intercepted by Unicorn, so their bodies are never imported.
CTOR_HASH = '008951900d2e27160d55de46f049f320a72b5e23d2104d0d3c45a38f14e80214'
PAIR_HASH = '30638e6e8e8f53637f0217fb93c74803178a64c75b09f8d0f9ff93ebacd7b26b'
COUNT = (0x23c, 0x282, 0x2bc, 0x2f4)
CONFIG = (0x231, 0x246, 0x290, 0x2b1, 0x2c2, 0x2fe)
SHOOT = (0x236, 0x24f, 0x29d)
RELOAD = (0x2b6, 0x2d1, 0x306)


def sections(image):
    if len(image) < 0x178 or image[:4] != b'XBEH':
        raise ValueError('Invalid XBE header')
    base, headers = struct.unpack_from('<II', image, 0x104)
    cert, count, table = struct.unpack_from('<III', image, 0x118)
    cert -= base
    table -= base
    if not (0 < count <= 128 and 0x178 <= table <= headers - 56 * count
            and 0x178 <= cert <= headers - 12 and headers <= len(image)):
        raise ValueError('Invalid XBE section table or certificate')
    if struct.unpack_from('<I', image, cert + 8)[0] != 0x54540003:
        raise ValueError('Expected Max Payne for the original Xbox')
    for index in range(count):
        flags, address, _, start, size = struct.unpack_from('<5I', image, table + 56 * index)
        if not size:
            continue
        if start + size > len(image) or address < base or address + size > 0x800000:
            raise ValueError(f'Invalid XBE section {index}')
        if flags & 4:  # XBE_SECTION_EXECUTABLE
            yield address, start, size


def compatible_code(image):
    """Return only verified fragments, rebased into a private emulator layout."""
    executable = list(sections(image))
    matches = []
    for address, start, size in executable:
        end = start + size
        pos = start
        while True:
            # Standard x86 SEH prologue after the handler address.
            hit = image.find(bytes.fromhex('64a1000000005064892500000000'), pos, end)
            if hit < 0:
                break
            pos = hit + 1
            offset = hit - 7
            if offset < start + 0x300 or offset + 0x6a7 > end:
                continue
            code = bytearray(image[offset:offset + 0x6a7])
            for slot in (3, *COUNT, *CONFIG, *SHOOT, *RELOAD):
                struct.pack_into('<I', code, slot, 0)
            if sha256(code).hexdigest() != CTOR_HASH:
                continue
            helper = image[offset - 0x300:offset - 0x300 + 0x1b7]
            if sha256(helper).hexdigest() != PAIR_HASH:
                continue
            # Verify each original accessor before routing the calls to the
            # isolated copies. Never map any other section of an unknown XBE.
            va = address + offset - start
            def operand(i):
                return struct.unpack_from('<I', image, offset + i)[0]
            config = operand(COUNT[0])
            if any(operand(i) != config for i in COUNT) or any(operand(i) != config + 4 for i in CONFIG):
                continue
            def accessor(slots, expected):
                for i in slots:
                    target = (va + i + 4 + operand(i)) & 0xffffffff
                    if not any(image[s+target-a:s+target-a+4] == expected
                               for a, s, n in executable if a <= target <= a+n-4):
                        return False
                return True
            shoot = bytes.fromhex('8b4108c3')
            reload_action = bytes.fromhex('8b4114c3')
            if not accessor(SHOOT, shoot) or not accessor(RELOAD, reload_action):
                continue
            # Internal relative calls (including both hooks) are covered by
            # the hashes. Only the two getters and configuration move here.
            ctor, globals_va = 0x200000, 0x300000
            for slots, value in ((COUNT, globals_va), (CONFIG, globals_va + 4)):
                for i in slots:
                    struct.pack_into('<I', code, i, value)
            for slots, target in ((SHOOT, 0x400000), (RELOAD, 0x400010)):
                for i in slots:
                    struct.pack_into('<i', code, i, target - ctor - i - 4)
            layout = (ctor, ctor - 0x9f0, ctor - 0x4a0, globals_va)
            fragments = [(ctor, bytes(code)), (ctor - 0x300, helper),
                         (0x400000, shoot), (0x400010, reload_action)]
            matches.append((layout, fragments))
            if len(matches) > 1:
                raise ValueError('Ambiguous animation layout')
    if not matches:
        raise ValueError('No verified animation layout found')
    return matches[0]
