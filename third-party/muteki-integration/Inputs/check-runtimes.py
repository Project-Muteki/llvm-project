"""Audit the Stage 8B archives, including members not used by the probes."""

from pathlib import Path
import re
import subprocess
import sys


def output(*args):
    return subprocess.check_output(args, text=True)


def check(ok, message):
    if not ok:
        raise SystemExit(message)


# LLD does not merge all input attributes. Check every member, not just the
# first object selected for the final ELF.
report = output('llvm-readelf', '-hASrW', *sys.argv[1:])
Path('runtimes.readelf').write_text(report)
members = report.split('File: ')[1:]
check(members, 'No runtime objects')
for member in members:
    name = member.splitlines()[0]
    check(re.search(r'Flags:\s+0x5000000\b', member) and
          'little endian' in member and 'Description: ARM v4T\n' in member,
          f'{name}: expected little-endian Armv4T EABI5')
    check(not re.search(r'TagName: (FP_arch|ABI_VFP_args|Advanced_SIMD_arch)|\.note\.GNU-stack', member),
          f'{name}: unexpected FP/SIMD attributes or stack note')
    if not name.endswith('.S.obj)'):
        check('Description: 2-byte\n' in member and 'Description: Packed\n' in member,
              f'{name}: expected short wchar_t and enums')

relocs = set(re.findall(r'\bR_ARM_\w+', report))
allowed = {'R_ARM_ABS32', 'R_ARM_CALL', 'R_ARM_JUMP24', 'R_ARM_NONE',
           'R_ARM_PREL31', 'R_ARM_REL32'}
check(relocs <= allowed, f'Unexpected relocations: {sorted(relocs - allowed)}')

# A whole-archive partial link resolves cross-member and cross-archive calls.
undefined = set(output('llvm-nm', '-uj', 'runtimes.o').split())
external = {'__exidx_start', '__exidx_end', 'abort', 'memcmp', 'memcpy', 'memmove', 'memset'}
check(undefined <= external, f'Unexpected dependencies: {sorted(undefined - external)}')
check({'__exidx_start', '__exidx_end'} <= undefined, 'Missing bare-metal EHABI index lookup')
defined = set(output('llvm-nm', '-gj', '--defined-only', 'runtimes.o').split())
required = {'__aeabi_' + suffix for suffix in (
    'uidiv idiv uidivmod idivmod idiv0 ldiv0 uldivmod ldivmod lmul '
    'dadd dmul ddiv dcmpeq dcmpun d2iz fmul memcpy memmove memset memclr '
    'unwind_cpp_pr0 unwind_cpp_pr1 unwind_cpp_pr2').split()}
required.update({'_Unwind_Backtrace', '_Unwind_RaiseException', '_Unwind_Resume',
                 '_Unwind_VRS_Get', '_Unwind_VRS_Set', '__gnu_unwind_frame'})
check(required <= defined, f'Missing runtime helpers: {sorted(required - defined)}')
check('__aeabi_read_tp' not in defined, 'The thread pointer belongs to Muteki OS support')

asm = output('llvm-objdump', '-d', '--mcpu=arm7tdmi', 'runtimes.o')
Path('runtimes.dis').write_text(asm)
for line in asm.splitlines():
    if '<unknown>' in line:
        # LLVM's pre-v6 disassembler leaves MUL/MLA and long multiplies
        # undecoded. Only permit the two Arm multiply encoding classes.
        word = int(line.split()[1], 16)
        check(word >> 28 != 15 and (word & 0x0fc000f0 == 0x00000090 or
                                    word & 0x0f8000f0 == 0x00800090), line)
    check(not re.search(r'\t(v\w+|blx|clz|movw|movt|[us]div|ldrex|strex)\b', line), line)
print(f'PASS: {len(members)} Armv4T runtime objects; external symbols: {sorted(undefined)}')
