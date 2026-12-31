"""Check the probe's ELF and converted PE without executing target code."""

import sys
from collections import Counter

import pefile
from elftools.elf.descriptions import describe_reloc_type
from elftools.elf.elffile import ELFFile


def check(condition, message):
    if not condition:
        raise SystemExit(message)


def verify(elf, pe):
    symtab = elf.get_section_by_name('.symtab')
    symbols = {s.name: s['st_value'] for s in symtab.iter_symbols()}
    header = pe.OPTIONAL_HEADER
    base = header.ImageBase
    check(elf['e_type'] == 'ET_EXEC' and elf['e_machine'] == 'EM_ARM'
          and elf.elfclass == 32 and elf.little_endian, 'Expected Arm ELF32 LE executable')
    check(elf['e_flags'] == 0x05000200, 'Expected EABI5 soft-float ELF flags')
    check(base == 0x400000 and pe.FILE_HEADER.Machine == 0x1c0 and header.Magic == 0x10b,
          'Expected Arm PE32 at 0x400000')
    # IMAGE_SCN_MEM_{EXECUTE,READ,WRITE} occupy the top three bits.
    permissions = [(s.Name.rstrip(b'\0'), s.Characteristics >> 29) for s in pe.sections]
    check(permissions == [(b'.text', 3), (b'.rdata', 2), (b'.data', 6), (b'.reloc', 2)],
          f'Expected RX/R/RW/R PE sections, got {permissions}')
    directory = header.DATA_DIRECTORY[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_BASERELOC']]
    check(directory.VirtualAddress == pe.sections[-1].VirtualAddress and
          directory.Size == pe.sections[-1].Misc_VirtualSize > 0, 'Invalid PE relocation directory')
    check(elf['e_entry'] == symbols['_start'] == base + header.AddressOfEntryPoint,
          'ELF and PE entry points differ')
    print(f"_start={elf['e_entry']:#x}, PE base={base:#x}, entry RVA={header.AddressOfEntryPoint:#x}")

    segments = Counter(seg['p_type'] for seg in elf.iter_segments())
    check(segments == {'PT_LOAD': 3, 'PT_ARM_EXIDX': 1, 'PT_TLS': 1},
          f'Unexpected program headers for the probe: {segments}')
    exidx = next(elf.iter_segments(type='PT_ARM_EXIDX'))
    check(exidx['p_vaddr'] == symbols['__exidx_start'] and
          exidx['p_filesz'] == symbols['__exidx_end'] - symbols['__exidx_start'] > 0,
          'Invalid Arm unwind index boundaries')
    loads = list(elf.iter_segments(type='PT_LOAD'))
    check([p['p_flags'] for p in loads] == [5, 4, 6], 'Expected RX, R, RW loads')
    check(loads[0]['p_vaddr'] == 0x401000, 'Unexpected RX address')
    bss = elf.get_section_by_name('.bss')
    check(bss['sh_addr'] <= symbols['probe_bss'] < bss['sh_addr'] + bss['sh_size'],
          'Expected probe_bss in .bss')
    for seg, name in zip(loads, (b'.text', b'.rdata', b'.data')):
        addr = seg['p_vaddr']
        section = next(s for s in pe.sections if s.Name.rstrip(b'\0') == name)
        check(seg['p_align'] == 4096 and addr % 4096 == 0 and addr == base + section.VirtualAddress,
              f'Unexpected address for {name!r}')
        check(seg['p_memsz'] == section.Misc_VirtualSize, f'{name!r} virtual size differs')
        check(seg.data() == section.get_data()[:seg['p_filesz']], f'{name!r} contents differ')
        print(f"{name.decode()}: VA={addr:#x}, file={seg['p_filesz']:#x}, memory={seg['p_memsz']:#x}")

    tls = next(elf.iter_segments(type='PT_TLS'))
    tbss = elf.get_section_by_name('.tbss')
    # The SDK's zero-fill size excludes alignment padding, unlike PT_TLS.
    check(tls['p_vaddr'] == symbols['__tdata_start'] and
          tls['p_filesz'] == symbols['__tdata_end'] - symbols['__tdata_start'] and
          symbols['__tbss_start'] == symbols['__tdata_end'] and
          symbols['__tbss_end'] - symbols['__tbss_start'] == tbss['sh_size'] and
          tls['p_vaddr'] + tls['p_memsz'] == tbss['sh_addr'] + tbss['sh_size'],
          'Unexpected TLS template or boundary symbols for the probe')
    check(symbols['probe_tdata'] < tls['p_filesz'] <= symbols['probe_tbss'] < tls['p_memsz'],
          'TLS probes are missing or misplaced')
    print(f"TLS: file={tls['p_filesz']:#x}, memory={tls['p_memsz']:#x}")

    expected = {}
    counts = Counter()
    for section in elf.iter_sections():
        check(section['sh_type'] != 'SHT_RELA', 'Unexpected RELA section')
        if section['sh_type'] == 'SHT_REL' and elf.get_section(section['sh_info'])['sh_flags'] & 2:
            table = elf.get_section(section['sh_link'])
            for rel in section.iter_relocations():
                kind = describe_reloc_type(rel['r_info_type'], elf)
                counts[kind] += 1  # Multiple REL records may share an offset.
                if kind in ('R_ARM_ABS32', 'R_ARM_TARGET1'):
                    sym = table.get_symbol(rel['r_info_sym'])
                    # A missing weak symbol stays null at every image base.
                    if sym['st_shndx'] == 'SHN_UNDEF' and sym['st_info']['bind'] == 'STB_WEAK':
                        continue
                    expected[rel['r_offset'] - base] = kind
    print('Relocations against allocated sections:', dict(sorted(counts.items())))
    entries = [r for block in pe.DIRECTORY_ENTRY_BASERELOC for r in block.entries if r.type]
    check(all(r.type == pefile.RELOCATION_TYPE['IMAGE_REL_BASED_HIGHLOW'] for r in entries),
          'Unexpected PE relocation type')
    highlow = {r.rva for r in entries}
    check(len(highlow) == len(entries), 'Duplicate PE relocation')
    mismatch = sorted(highlow ^ expected.keys())
    check(not mismatch, f'ELF/PE relocation mismatch at RVAs: {list(map(hex, mismatch))}')
    print(f'PE HIGHLOW sites: {len(highlow)}')
    init = elf.get_section_by_name('.init_array')
    check(init['sh_addr'] == symbols['__init_array_start'] == symbols['__tdata_end'] and
          init['sh_size'] == symbols['__init_array_end'] - symbols['__init_array_start'],
          'Unexpected init array boundaries or .tbss consumed data space')
    init_data = init.data()
    ctor = next(init['sh_addr'] + i for i in range(0, len(init_data), 4)
                if int.from_bytes(init_data[i:i + 4], 'little') == symbols['probe_ctor'])
    pointers = [(symbols['probe_pointer'], symbols['probe_rodata']), (ctor, symbols['probe_ctor'])]
    for site, value in pointers:
        check(site - base in highlow, f'Missing ELF or PE relocation at {site:#x}')
        check(pe.get_dword_at_rva(site - base) == value, f'Wrong pointer at {site:#x}')
        print(f'{site:#x} -> {value:#x}: {expected[site - base]} -> HIGHLOW at RVA {site - base:#x}')
    pe.relocate_image(base + 0x100000)
    for site, value in pointers:
        check(pe.get_dword_at_rva(site - base) == value + 0x100000, 'Rebase failed')
    print('PASS: data pointer and constructor rebased in memory by +0x100000')


if __name__ == '__main__':
    with open(sys.argv[1], 'rb') as stream:
        verify(ELFFile(stream), pefile.PE(sys.argv[2]))
