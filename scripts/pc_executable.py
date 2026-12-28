"""Find the animation transition rules in the Windows maxpayne.exe.

The rules are built by a constructor, not stored as a table. Only that function
runs, in an emulator that has no access to anything else.
"""
import re
import struct

# mov edi,esi / mov ebx,450 / mov ecx,edi / call rule / add edi,24 / dec ebx / jne
LOOP = re.compile(rb'\x8b\xfe\xbb\xc2\x01\x00\x00\x8b\xcf\xe8....\x83\xc7\x18\x4b\x75\xf3', re.S)
LOOP_OFFSET = 0x22
# Calls in the constructor, by their distance from its start.
ALLOCATE = (0x64, 0x96, 0x112, 0x177)  # the first removes its argument from the stack
SHOOT_START, WEAPON_COUNT, RELOAD_START = 0x34e, 0x357, 0x3a8
PHASE_PAIR, COPY_PAIR = 0x5f3, 0x620
ALLOCATION_COUNTER = 0x9e  # operand: the address of a pointer to it
GROUP = 70  # each pair holds in all four copies of the first actions


def sections(image):
    header = struct.unpack_from('<I', image, 0x3c)[0] if len(image) > 0x40 and image[:2] == b'MZ' else 0
    if not header or image[header:header + 6] != b'PE\0\0\x4c\x01':
        raise ValueError('maxpayne.exe is not a 32-bit Windows program')
    count = struct.unpack_from('<H', image, header + 6)[0]
    optional = struct.unpack_from('<H', image, header + 20)[0]
    base = struct.unpack_from('<I', image, header + 52)[0]
    for index in range(count):
        entry = header + 24 + optional + 40 * index
        size, address, length, offset = struct.unpack_from('<4I', image, entry + 8)
        yield base + address, max(size, length), image[offset:offset + length]


def constructor(image):
    found = []
    for address, _, data in sections(image):  # some copies do not mark their code as such
        found += [address + m.start() - LOOP_OFFSET for m in LOOP.finditer(data)]
    if len(found) != 1:
        raise ValueError('Cannot find the animation rules in maxpayne.exe. Copies that a store has encrypted '
                         'cannot be read' if not found else 'Ambiguous animation rules in maxpayne.exe')
    return found[0]


def transition_rules(image, action_ids, rule_count, rule_size):
    from unicorn import Uc, UC_ARCH_X86, UC_HOOK_CODE, UC_MODE_32, UcError
    from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

    start = constructor(image)
    cpu = Uc(UC_ARCH_X86, UC_MODE_32)
    cpu.mem_map(0, 0x1000)  # exception chain at fs:0
    parts = list(sections(image))
    low = min(p[0] for p in parts) & ~0xffff
    high = (max(p[0] + p[1] for p in parts) + 0xffff) & ~0xffff
    if low < 0x1000 or high - low > 64 << 20:
        raise ValueError('Unexpected layout of maxpayne.exe')
    cpu.mem_map(low, high - low)
    for address, _, data in parts:
        cpu.mem_write(address, data)

    work = high + 0x100000
    rules, heap, counter, finished, stack = (work + n for n in (0, 0x8000, 0xe000, 0xe100, 0x1f000))
    cpu.mem_map(work, 0x20000)

    def call(offset):
        address = start + offset
        opcode, relative = struct.unpack('<Bi', cpu.mem_read(address, 5))
        if opcode != 0xe8:
            raise ValueError('Unexpected animation rule code in maxpayne.exe')
        return address + 5 + relative

    pointer = struct.unpack('<I', cpu.mem_read(start + ALLOCATION_COUNTER, 4))[0]
    cpu.mem_write(pointer, struct.pack('<I', counter))
    shoot = action_ids['shootempty']
    results = {call(WEAPON_COUNT): action_ids['shootpainkiller'] - shoot + 1,
               call(SHOOT_START): shoot, call(RELOAD_START): action_ids['reloadempty']}
    allocators = {call(n): 8 if n == ALLOCATE[0] else 4 for n in ALLOCATE}
    pairs = {call(COPY_PAIR): set(), call(PHASE_PAIR): set()}
    if len(results) != 3 or len(pairs) != 2:
        raise ValueError('Unexpected animation rule code in maxpayne.exe')
    used = [heap]

    def hook(uc, address, _size, _user):
        stack_pointer = uc.reg_read(UC_X86_REG_ESP)
        back, first, second = struct.unpack('<3I', uc.mem_read(stack_pointer, 12))
        pop = 4
        if address in results:
            value = results[address]
        elif address in allocators:
            value, pop = used[0], allocators[address]
            used[0] += (first + 15) & ~15
            if used[0] > counter:
                raise ValueError('Animation rules need too much memory')
        else:
            for n in range(4):
                pairs[address].add(tuple(sorted((first + n * GROUP, second + n * GROUP))))
            value, pop = 0, 12
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_ESP, stack_pointer + pop)
        uc.reg_write(UC_X86_REG_EIP, back)

    for address in (*results, *allocators, *pairs):
        cpu.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)
    cpu.mem_write(stack, struct.pack('<I', finished))
    cpu.reg_write(UC_X86_REG_ESP, stack)
    cpu.reg_write(UC_X86_REG_ECX, rules)
    try:
        cpu.emu_start(start, finished, count=200_000)
    except UcError as error:
        raise ValueError('Could not read the animation rules from maxpayne.exe') from error
    if cpu.reg_read(UC_X86_REG_EIP) != finished:
        raise ValueError('The animation rule code of maxpayne.exe did not finish')
    copy, phase = map(sorted, pairs.values())
    return bytes(cpu.mem_read(rules + 8, rule_count * rule_size)), copy, phase
