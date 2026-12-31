"""Check the providers in standalone C/C++ LLD maps, including hidden helpers."""

from pathlib import Path
import re
import sys


lib = Path(sys.argv[1])
link_map = Path(sys.argv[2])
name = link_map.stem
builtins = 'libclang_rt.builtins-armv4t.a'
expected = {
    '_start': 'crt0.o',
    '__do_init': 'crtbegin.o',
    '__do_fini': 'crtbegin.o',
    '__dso_handle': 'crtbegin.o',
    '__libc_init_array': 'libc.a',
    '__libc_fini_array': 'libc.a',
    '_tls_errno': 'libc.a',
    'sqrt': 'libm.a',
    '__aeabi_uldivmod': builtins,
    '__aeabi_unwind_cpp_pr0': 'libunwind.a',
    '__aeabi_read_tp': 'libmuteki-osdep.a',
    'lmalloc': 'libmuteki-shims.a',
}
if name.endswith('-mutekix'):
    expected['mutekix_time_get_quantum'] = 'libmutekix.a'

if '-cxx' in name:
    expected.update({
        'std::__1::pmr::get_default_resource()': 'libc++.a',
        'operator new(unsigned int, std::align_val_t)': 'libc++abi.a',
        '__cxa_guard_acquire': 'libc++abi.a',
        '__dynamic_cast': 'libc++abi.a',
        '__cxa_throw': 'libc++abi.a',
        '__cxa_rethrow': 'libc++abi.a',
        '__cxa_end_cleanup': 'libc++abi.a',
        '__gxx_personality_v0': 'libc++abi.a',
        '_Unwind_RaiseException': 'libunwind.a',
        '_Unwind_Resume': 'libunwind.a',
        '__cxa_atexit': 'libc.a',
        'wcslen': 'libc.a',
    })

allowed = {str(lib / file) for file in expected.values()}
if '-cxx' in name:
    allowed.add(f'{name}-c.o')
allowed.update({str(lib / 'crtend.o'), f'{name}.o', f'{name}-base.o', '<internal>'})
# LLD prints each input section as file[(member)]:(section), followed by
# its retained symbols. --why-extract alone cannot check section GC or aliases.
source = None
found = {}
for line in link_map.read_text().splitlines():
    fields = line.split(maxsplit=4)
    if len(fields) != 5:
        continue
    item = fields[4]
    # A demangled C++ name can also contain '::(anonymous namespace)'.
    section = re.search(r'(?<!:):\(', item)
    if section:
        source = item[:section.start()].split('(', 1)[0]
        if source not in allowed:
            raise SystemExit(f'{name}: unexpected input {source}')
    elif item in expected:
        found[item] = source
    elif item in ('_init', '_fini') or item.startswith('__emutls'):
        raise SystemExit(f'{name}: unexpected symbol {item}')
for symbol, file in expected.items():
    if found.get(symbol) != str(lib / file):
        raise SystemExit(f'{name}: expected {symbol} from {file}, got {found.get(symbol)}')
print(f'PASS: {name}: staged inputs and {len(expected)} symbol providers')
