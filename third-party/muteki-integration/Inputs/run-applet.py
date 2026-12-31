"""Execute a converted probe, including the SDK CRT, with single-thread OS stubs."""

import struct
import sys

import pefile
from elftools.elf.elffile import ELFFile
from unicorn import (Uc, UcError, UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_INTR,
                     UC_MODE_ARM, UC_PROT_EXEC, UC_PROT_READ, UC_PROT_WRITE)
from unicorn.arm_const import (UC_CPU_ARM_TI925T, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_SP)

from verify import check


# Keep the preferred base unmapped during the rebased run. Do not load ELF
# bytes or use ELF relocations: only the PE is available to the real loader.
ARGS = 0x100000
HEAP = 0x200000
STACK_TOP = 0x310000
RETURN = 0x800000
PATH = b'C:\\PROBE.EXE\0'


def word(cpu, address):
    return int.from_bytes(cpu.mem_read(address, 4), 'little')


def load(cpu, filename, delta):
    pe = pefile.PE(filename)
    base = pe.OPTIONAL_HEADER.ImageBase + delta
    if delta:
        pe.relocate_image(base)
    for section in pe.sections:
        if section.Name.rstrip(b'\0') == b'.reloc':
            continue
        addr = base + section.VirtualAddress
        size = section.Misc_VirtualSize
        perms = UC_PROT_READ if section.IMAGE_SCN_MEM_READ else 0
        if section.IMAGE_SCN_MEM_EXECUTE:
            perms |= UC_PROT_EXEC
        if section.IMAGE_SCN_MEM_WRITE:
            perms |= UC_PROT_WRITE
        cpu.mem_map(addr, (size + 4095) & ~4095, perms)
        cpu.mem_write(addr, bytes(section.get_data()[:size]))
    return base, base + pe.OPTIONAL_HEADER.AddressOfEntryPoint


def run(filename, symbols, delta, standalone=False, cxx=False):
    cpu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    cpu.ctl_set_cpu_model(UC_CPU_ARM_TI925T)  # Armv4T
    base, entry = load(cpu, filename, delta)
    cpu.mem_map(STACK_TOP - 65536, 65536, UC_PROT_READ | UC_PROT_WRITE)
    cpu.reg_write(UC_ARM_REG_LR, RETURN)
    if symbols is None:
        # Stage 8B has only an Arm entry point, a stack and the two archives.
        cpu.reg_write(UC_ARM_REG_SP, STACK_TOP)
        cpu.emu_start(entry, RETURN, count=1_000_000)
        check(cpu.reg_read(UC_ARM_REG_PC) == RETURN and
              cpu.reg_read(UC_ARM_REG_SP) == STACK_TOP, 'Invalid bootstrap return')
        code = cpu.reg_read(UC_ARM_REG_R0)
        check(code == 0, f'Bootstrap failed at {base:#x}: return {code}')
        print(f'PASS: {filename} at {base:#x}: arithmetic and EHABI backtrace')
        return

    # muteki/loader.h: protocol v4 passes a path, a pointer to the MAIN
    # subroutine number (0) and two pointers to null user arguments.
    rw = UC_PROT_READ | UC_PROT_WRITE
    cpu.mem_map(ARGS, 4096, rw)
    cpu.mem_write(ARGS, struct.pack('<4I', ARGS + 28, ARGS + 16, ARGS + 20, ARGS + 24))
    cpu.mem_write(ARGS + 28, PATH)
    cpu.mem_map(HEAP, 65536, rw)
    # Make missing .tbss initialization visible even on a fresh emulator.
    cpu.mem_write(HEAP, b'\xa5' * 65536)
    sp = STACK_TOP - (4 if delta else 0)  # Exercise both CRT alignment paths.
    cpu.reg_write(UC_ARM_REG_SP, sp)
    cpu.reg_write(UC_ARM_REG_R0, 4)
    cpu.reg_write(UC_ARM_REG_R1, ARGS)
    cpu.reg_write(UC_ARM_REG_R2, 0)

    next_free = HEAP
    live = set()

    def syscall(cpu, interrupt, _):
        nonlocal next_free
        pc = cpu.reg_read(UC_ARM_REG_PC)
        svc = word(cpu, pc - 4)
        stack = cpu.reg_read(UC_ARM_REG_SP)
        # These six one-argument SDK shims push the argument and then LR.
        arg = word(cpu, stack + 4)
        check(interrupt == 2 and svc >> 16 == 0xef01, f'Unexpected trap at {pc - 4:#x}')
        call = svc & 0xffff
        if call == 0x12:  # OSInitCriticalSection
            cpu.mem_write(arg, struct.pack('<I16x', 0x202))
        elif call == 0x13:  # OSEnterCriticalSection; also used to discover the thread
            cpu.mem_write(arg + 4, struct.pack('<I', ARGS + 256))
        elif call in (0x14, 0x15):  # OSLeaveCriticalSection / OSDeleteCriticalSection
            cpu.mem_write(arg + 4, bytes(4))
        elif call == 0x37:  # lmalloc
            address = next_free
            next_free += (arg + 7) & ~7
            check(next_free <= HEAP + 65536, 'Test heap exhausted')
            live.add(address)
            cpu.reg_write(UC_ARM_REG_R0, address)
        elif call == 0x3a:  # _lfree
            check(arg in live, f'Invalid free at {arg:#x}')
            live.remove(arg)
        else:
            raise SystemExit(f'Unexpected Muteki SVC {svc:#x} at {pc - 4:#x}')
        cpu.reg_write(UC_ARM_REG_SP, stack + 8)
        cpu.reg_write(UC_ARM_REG_PC, word(cpu, stack))

    events = []
    # The SDK's libstdc++ can retain its emergency exception pool, allocated
    # before main. Require the exception object itself to be released.
    before_main = set()
    unwind = '__cxa_throw' in symbols
    cleanup_lr = None

    def observe(cpu, address, size, name):
        nonlocal cleanup_lr
        events.append(name)
        if name == '__cxa_end_cleanup':
            cleanup_lr = cpu.reg_read(UC_ARM_REG_LR)
        elif name == '_Unwind_Resume':
            check(cpu.reg_read(UC_ARM_REG_LR) == cleanup_lr,
                  'EHABI cleanup did not preserve the caller LR')
        if name == 'main':
            before_main.update(live)
            argc = cpu.reg_read(UC_ARM_REG_R0)
            argv = cpu.reg_read(UC_ARM_REG_R1)
            check(argc == 1 and cpu.mem_read(word(cpu, argv), len(PATH)) == PATH,
                  'Incorrect startup arguments')
            check(cpu.reg_read(UC_ARM_REG_SP) % 8 == 0, 'Misaligned stack at main')
        elif name == 'exit':
            code = cpu.reg_read(UC_ARM_REG_R0)
            check(code == 0, f'Probe failed: exit({code})')

    cpu.hook_add(UC_HOOK_INTR, syscall)
    expected = ['__libc_init_array', '__do_init'] if standalone else []
    expected.append('probe_ctor')
    if cxx:
        expected.append('__cxa_atexit')
    expected.append('main')
    if cxx:
        expected.extend(['__cxa_guard_acquire', '__cxa_atexit', '__cxa_guard_release',
                         '__cxa_guard_acquire', '__cxa_throw', '_Unwind_RaiseException',
                         '__cxa_end_cleanup',
                         '_Unwind_Resume', '__cxa_begin_catch', '__cxa_rethrow',
                         '_Unwind_RaiseException', '__cxa_end_catch', '__cxa_end_cleanup',
                         '_Unwind_Resume', '__cxa_begin_catch', '__cxa_end_catch'])
    elif unwind:
        expected.extend(['__cxa_throw', '_Unwind_RaiseException', '__cxa_begin_catch',
                         '__cxa_end_catch'])
    expected.append('exit')
    if standalone:
        expected.append('probe_atexit')
    expected.append('__libc_fini_array')
    if cxx:
        expected.append('check_destroyed')
    if standalone:
        expected.extend(['probe_dtor', '__do_fini'])
    expected.append('osdep_utls_cfini')
    for name in set(expected):
        address = (symbols[name] + delta) & ~1  # Clear Thumb pointer bit.
        cpu.hook_add(UC_HOOK_CODE, observe, name, begin=address, end=address)
    try:
        cpu.emu_start(entry, RETURN, count=1_000_000)
    except UcError as e:
        raise SystemExit(f'{e} at PC={cpu.reg_read(UC_ARM_REG_PC):#x}, events={events}') from e
    check(cpu.reg_read(UC_ARM_REG_PC) == RETURN, 'CRT did not return within instruction limit')
    check(events == expected, f'Unexpected execution order: {events}')
    check(cpu.reg_read(UC_ARM_REG_SP) == sp and cpu.reg_read(UC_ARM_REG_R0) == 0,
          'CRT did not restore SP and return success')
    check(next_free != HEAP and (live <= before_main if unwind and not cxx else not live),
          f'Unexpected heap state after exit: {live}')
    print(f'PASS: {filename} at {base:#x}: {" -> ".join(events)} -> return 0')


if __name__ == '__main__':
    cxx = sys.argv[1] == '--standalone-cxx'
    standalone = cxx or sys.argv[1] == '--standalone'
    elf, image = sys.argv[2:] if standalone else sys.argv[1:]
    symbols = None
    if elf != '--bootstrap':
        with open(elf, 'rb') as stream:
            symtab = ELFFile(stream).get_section_by_name('.symtab')
            symbols = {s.name: s['st_value'] for s in symtab.iter_symbols()}
    for delta in (0, 0x100000):
        run(image, symbols, delta, standalone, cxx)
