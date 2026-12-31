# Besta SDK integration tests

For the [standalone SDK](../../../muteki-sdk/README.md), use `check-llvm-toolchain` or run `check-c-sdk.sh --installed <SDK prefix> <output directory>` after relocating it. These link-only checks need no converter or emulator.

`check-besta` is an optional lit suite. It is not part of `check-all`. See the [build guide](../../BESTA_BUILD.md#5-run-the-optional-sdk-integration-suite) for setup and [Stage 7A](../../BESTA_PORT_PLAN.md#7a-extend-the-sdk-independent-clang-and-lld-tests) for tests that do not need a Muteki SDK.

From the repository root, with an ARM-enabled Clang/LLD build and the SDK on `PATH`:

```bash
cmake -S llvm -B "$BUILD" -DLLVM_ENABLE_BESTA_TESTS=ON
ninja -C "$BUILD" check-besta
"$BUILD/bin/llvm-lit" -a third-party/muteki-integration/thumb-runtime.test
```

Each test builds its own inputs under `$BUILD/third-party/muteki-integration/Output/`. `llvm-lit -a` shows commands and successful probe output. External dependencies are detected at test time. Missing dependencies produce `UNSUPPORTED`, not a pass. Check the summary for **seven passes** when running the full matrix.

| Test | Checks | Requirements beyond the SDK's GCC and ld |
| --- | --- | --- |
| `gnu-link.test` | Same-object ELF comparison with the GCC driver, both spellings, TLS provider and partial link | None |
| `lld-link.test` | Both spellings, partial link and section GC | None |
| `mixed-abi.test` | C to C++ calls with GCC and Clang in both directions | SDK G++, `qemu-arm` |
| `pe-conversion.test` | ELF/PE correspondence and offline rebasing for all six C images | `elf2bestape`, `pefile`, `pyelftools` |
| `runtime.test` | Arm applet with GCC, Clang + GNU ld, and Clang + LLD with and without section GC | Conversion dependencies and Unicorn |
| `thumb-runtime.test` | Arm/Thumb transitions with both linkers | Conversion dependencies and Unicorn |
| `unwind-runtime.test` | Three C++ throw/catch images | Conversion dependencies, Unicorn and SDK G++ |

The runtime tests execute each PE at two bases. The [Stage 6 measurements](#stage-6--end-to-end-validation) below provide the reference results. The standalone capture is for investigating SDK changes, not a prerequisite for lit.

## Standalone runtime bootstrap (Stage 8B)

[bootstrap-runtime.sh](../../../muteki-sdk/runtimes/bootstrap-runtime.sh) is independent of `check-besta` and the installed Muteki SDK. Follow the [build and execution instructions](../../BESTA_RUNTIME_PLAN.md#8b-bootstrap-the-llvm-sysroot-and-compiler-runtimes) to stage the headers, audit both archives and link [bootstrap.c](Inputs/bootstrap.c) in Arm and Thumb modes. The `--bootstrap` mode of [run-applet.py](Inputs/run-applet.py) executes these converted probes with a stack but no OS stubs or SDK CRT. It does not replace the applet tests.

## Standalone C applets (Stage 8C)

[build-c-sdk.sh](../../../muteki-sdk/runtimes/build-c-sdk.sh) builds a fresh C sysroot from source, including the LLVM runtimes. [check-c-sdk.sh](check-c-sdk.sh) takes the same build directory and requires `elf2bestape` and `BESTA_PYTHON` with the conversion and Unicorn modules. See the [Stage 8C commands](../../BESTA_RUNTIME_PLAN.md#8c-prove-a-standalone-c-applet-first). Neither script requires the GNU SDK or runs under `check-all`.

The check links Arm and Thumb applets with and without section GC, plus Arm with mutekix and Arm with fast math. For each it checks LLD inputs and symbol providers, verifies ELF/PE layout and relocation sites, and runs the converted PE at both bases. Replay a case with `"$BESTA_PYTHON" -B third-party/muteki-integration/Inputs/run-applet.py --standalone "$out/applets/arm.elf" "$out/applets/arm.exe"` from `llvm-project/`.

## Standalone C++ and driver links (Stage 8D)

[build-cxx-sdk.sh](../../../muteki-sdk/runtimes/build-cxx-sdk.sh) takes an 8C build directory and a new output directory. It copies the C sysroot, installs the static C++ libraries and headers, and audits archive dependencies. Run `check-c-sdk.sh --driver <output-directory>` for the six C cases and four C++17 cases (Arm/Thumb, with/without GC). These use the driver's default files instead of `-nostdlib`. See the [8D commands and limitations](../../BESTA_RUNTIME_PLAN.md#8d-add-standalone-c-and-driver-support).

Inspect `driver-applets/` for dependencies, driver commands, maps, extraction reports and converted images. Use `Inputs/run-applet.py --standalone-cxx <elf> <exe>` for the C++ cases. It checks LR preservation across cleanup, catch/rethrow order, destructor registration and heap release at both bases. As in 8C, no GNU SDK, QEMU or lit feature is required.

## Stage 1 — installed Muteki SDK baseline

**Passed:** compiled `applet.c` at `-O2`, linked with the SDK, converted the ELF with `elf2bestape`, and verified both a data pointer and an init-array entry after an in-memory PE rebase. Repeated captures produced byte-identical ELF and PE files. Removing the pointer's `HIGHLOW` entry from a test copy made the check fail as expected. Stage 1 did not execute target code. See [stage 6](#stage-6--end-to-end-validation) for execution of the converted applets.

### Reproduce the GCC capture

Run `third-party/muteki-integration/capture.sh "$BUILD/besta-capture"` with `arm-none-bestaeabi-{gcc,g++,ld}` and `elf2bestape` on `PATH`. The original capture used `llvm-readelf` 21.1.8. Set `LLVM_READELF` to select another reader; the script falls back to the SDK's GNU readelf. Set `BESTA_PYTHON` to an interpreter containing `pyelftools` and `pefile` if needed.

The script replaces the following files in the specified directory (default: the local, git-ignored `out/`). To check another pair built from the same probe, run `python3 -B third-party/muteki-integration/Inputs/verify.py <elf> <exe>` with the same Python environment.

| Files | Contents |
| --- | --- |
| `sdk.txt`, `target.txt` | Versions, configure flags, sysroot, multilib, CRT/library queries and target options |
| `macros-{c,cxx,newlib}.txt` | Sorted `-dM -E` output in default C and C++ modes, and C with `newlib.h` |
| `compile.txt`, `link.txt`, `link-cxx.txt` | `-###` for the C compile, C link and comparison G++ link (dry run only) |
| `linker.txt`, `applet.map` | GNU ld `--verbose` script with GCC's layout flags, and actual link map |
| `applet.o`, `applet.elf`, `object.readelf`, `applet.readelf` | Object and final ELF with headers, Arm attributes, sections, symbols, relocations and executable program headers |
| `applet.exe`, `convert.log`, `verification.txt` | Deterministic PE, converter log and structural/rebase checks |

### Capture the compiler runtime dependencies

For the [Stage 8A inventory](../../BESTA_RUNTIME_PLAN.md#8a-record-what-the-current-sdk-supplies), run `CLANG="$BUILD/bin/clang" third-party/muteki-integration/capture-runtime.sh "$BUILD/besta-reference/runtime"` from the repository root. This standalone capture links the Arm, Thumb, section-GC and C++ probes with GNU ld and LLD. It saves the ELFs, maps, extraction details, symbol inventories and driver dry runs without installing runtimes or running emulators. It is not part of `check-besta`.

## Observed compiler and driver contract

- GCC **16.1.0**, GNU ld **2.46**, newlib **4.6.0**, `elf2bestape` **1.3.1**. One multilib (`.;`), single thread model, native TLS enabled. `newlib.h` defines `_WANT_REENT_THREAD_LOCAL=1`. The installed GCC configuration specifies `--disable-newlib-register-fini`, unlike the reference README example.
- Target `arm-none-bestaeabi`: little-endian Arm state, ARM7TDMI / Armv4T, Thumb interworking, AAPCS, soft float, `-mtp=soft`, EABI5. GCC and G++ define `__bestartos__`, `__bestaeabi__`, `__ARM_EABI__`, `__ELF__`, `__SOFTFP__`, `__USES_INITFINI__` as 1 and `__GXX_TYPEINFO_EQUALITY_INLINE` as 0. Plain `char` is unsigned; `wchar_t` is unsigned short (2 bytes); minimal enum size is 1 byte. Arm attributes agree. `-fno-short-wchar -fno-short-enums` gives unsigned int and a 4-byte minimum enum.
- With prefix `$P`, sysroot `$P/arm-none-bestaeabi` supplies `include/` and `lib/{crt0.o,libc.a,libm.a,libstdc++.a,libmuteki-osdep.a,libmuteki-shims.a}`. `$P/lib/gcc/arm-none-bestaeabi/16.1.0/` supplies `libgcc.a` and the other CRTs. `libg.a` and `crtfastmath.o` exist; `libc_p.a` did not resolve.
- GCC uses ld's **default `armelf_besta`** (no explicit `-m`), not the other available emulation `armelf`. Relevant order, omitting paths and plugin arguments:

  ```text
  -X -d -q -z max-page-size=0x1000 -z separate-code
  crti.o crtbegin.o crt0.o applet.o [G++ only: -lstdc++ -lm]
  --start-group -lgcc -lc -lmuteki-osdep -lmuteki-shims --end-group
  crtend.o crtn.o
  ```

## Observed ELF → PE contract

ELF32 LE Arm `ET_EXEC`, flags `0x05000200`, `_start` at `0x401348`. The first RX byte is `.init`, **not** `_start`. The three load segments have 4 KiB alignment; only `PT_ARM_EXIDX` and `PT_TLS` accompany them. Exact sizes and addresses below are observations for this build, not universal test expectations.

| Segment | VA | File / memory bytes | PE section / RVA |
| --- | ---: | ---: | --- |
| RX | `0x401000` | `0x7498 / 0x7498` | `.text / 0x1000` |
| R | `0x409000` | `0x8b0 / 0x8b0` | `.rdata / 0x9000` |
| RW | `0x40a000` | `0x2c0 / 0x1acc` | `.data / 0xa000` |

- `PT_TLS` has 4-byte alignment, 16 initialized and 20 zero-filled bytes. `__tdata_start=0x40a000`, `__tdata_end=__tbss_start=0x40a010`, `__tbss_end=0x40a024`. `.init_array` also begins at `0x40a010`: `.tbss` does **not** reserve those bytes in the normal data image. The probe object uses two `R_ARM_TLS_LE32` records and calls `__aeabi_read_tp`, provided by `libmuteki-osdep.a(src_osdep_utls.c.o)`.
- PE32 Arm image base `0x400000`, entry RVA `0x1348`, `.reloc` at RVA `0xc000`, 209 `HIGHLOW` sites. The file-backed bytes of all three loads matched their PE sections. `probe_pointer` (`R_ARM_ABS32`) at RVA `0xa038` pointed to `probe_rodata` at `0x409258`; the constructor slot (`R_ARM_TARGET1`) at RVA `0xa018` pointed to `0x401038`. Rebasing to `0x500000` moved both values by `0x100000`.
- Compare relocations against **allocated** sections separately from debug metadata. For example, `R_ARM_TLS_LDO32` appears in the full dump but not in any allocated target section. The converter accepted this ELF without padding warnings.

## Stage 3 — compiler interoperability

[mixed-abi.test](mixed-abi.test) uses `qemu-arm` (or `QEMU_ARM`) to run `Inputs/mixed-abi.c` in both directions: a C caller and a C++ callee with C linkage pass and return a four-byte record containing an enum and a wide character. Only a tiny exit stub uses the Linux ABI. It does **not** run the Muteki applet under Linux. [gnu-link.test](gnu-link.test) separately verifies that `libmuteki-osdep.a` supplies `__aeabi_read_tp`.

For the initial compatibility experiment, prebuilt Clang 21.1.8 targeted `arm-besta-none-eabi` with `-mcpu=arm7tdmi -mfloat-abi=soft -fshort-enums -fshort-wchar`. Both mixed calls passed under QEMU and the SDK resolved native TLS. The unmodified object caused `elf2bestape` to reject `PT_GNU_STACK`. Removing only `.note.GNU-stack` with `arm-none-bestaeabi-objcopy -R .note.GNU-stack` before linking made conversion and `verify.py` pass (209 HIGHLOW sites). This isolated the required compiler behavior; the patched target omits the note directly. The experiment is not an end-to-end test of the patched compiler.

## Stage 4 — GNU linker integration

[gnu-link.test](gnu-link.test) links the same object with GCC and both Clang target spellings, compares ELF bytes and checks that `-r` omits startup code. [pe-conversion.test](pe-conversion.test) converts and verifies the applets independently. Use `--gcc-toolchain=$P` on Clang invocations to select a particular SDK prefix, or `--gcc-install-dir=$P/lib/gcc/arm-none-bestaeabi/16.1.0` for a specific compiler installation. `--sysroot=$P/arm-none-bestaeabi` selects headers, libraries and `crt0.o`. The driver also searches relative to `-B` directories, Clang's installation and `arm-none-bestaeabi-gcc` on `PATH`. Clang now defaults to LLD. Use `-fuse-ld=ld` to select the GNU route, optionally together with `--ld-path` to select its executable. The installed SDK supplies `libg.a` and `crtfastmath.o` but not `libc_p.a`; profiling links are unsupported.

Validation used a focused executable built from the patched driver objects, not the full Clang frontend. Both link-only cases passed with GNU ld 2.46: ELF bytes matched the GCC driver for each object, PE entry RVAs were `0x1348` (GCC) and `0x1290` (stage 3), and each image had 209 HIGHLOW sites. Mixed C/C++ objects also linked in both directions. Neither this check nor the QEMU call test exercises Muteki runtime startup.

## Stage 5 — LLD integration

[lld-link.test](lld-link.test) uses the **patched LLD** built alongside Clang. A stock LLD lacks `armelf_besta`. The two Clang target spellings must produce identical ELF bytes **within** each linker, but GNU ld and LLD need only agree on the converter and runtime contracts.

The suite checks `-r` with each linker and runs `Inputs/verify.py` on normal and garbage-collected LLD images. The original script prototype used LLD 23.1.5. The replacement native emulation was tested with the patched Clang driver harness and an ELF-only LLD 24 harness (no bitcode/LTO), without an installed script. Both approaches produced these results with `elf2bestape` 1.3.1 for the GCC and stage 3 Clang objects:

| LLD link | Entry RVA | RX / R / RW addresses | TLS file / memory | PE HIGHLOW sites |
| --- | --- | --- | --- | --- |
| Default | `0x1270` | `0x401000`, `0x409000`, `0x40a000` | `0x10` / `0x24` | 209 |
| `--gc-sections` | `0x1270` | `0x401000`, `0x408000`, `0x409000` | `0x4` / `0xc` | 185 |

Both retained a single Arm unwind index and TLS segment and passed pointer and constructor rebasing. For the GCC, Clang and Thumb probe objects, the native default and an explicit `-T` using the previous script produced byte-identical deterministic PE files with the same ELF linker build. A `-Wl,-T,fragment.ld` test inserting a marker after `.data` also passed conversion and rebasing. Empty constructor-array boundaries must point inside a mapped load, not at the ELF header, or the converter rejects their absolute relocations. The smaller GC image drops unused SDK sections. The [SDK-free linker test](../../clang/test/Driver/arm-besta-lld.c) also checks a four-byte TLS template followed by eight bytes of zero-fill aligned to 32: `PT_TLS` covers `0x28` bytes, while `__tbss_end - __tbss_start` is only eight, matching GNU ld.

A separate prebuilt Clang Armv4T Thumb object required interworking stubs for `main` and `__aeabi_read_tp`. Without `--pic-veneer`, LLD placed absolute addresses in those stubs without emitting matching `R_ARM_ABS32` records. Conversion alone did not detect this. With the driver's position-independent stubs, `R_ARM_THM_CALL` survived and conversion and offline rebasing passed. An Armv7-A probe retained its MOVW/MOVT pairs and the converter explicitly rejected `R_ARM_MOVW_ABS_NC`. Stage 6 exercised the Armv4T images; the Armv7-A relocation remains unsupported.

## Stage 6 — end-to-end validation

After `check-besta`, replay a single image with the [configured interpreter](../../BESTA_BUILD.md#5-run-the-optional-sdk-integration-suite):

```bash
image="$BUILD/third-party/muteki-integration/Output/runtime.test.tmp.lld"
"$BESTA_PYTHON" -B third-party/muteki-integration/Inputs/run-applet.py "$image.elf" "$image.exe"
```

### Results with Clang and LLD 24.0.0git

The complete compiler and linker from `build-besta/bin` passed 37 `TripleTest.*` tests and 19 focused lit tests (9 Clang, 10 LLD). Both mixed C/C++ call directions passed under `qemu-arm`. No manual ABI flags, stack-note removal or linker scripts were needed. Both target spellings also produced identical ELF files per linker when compiling `applet.c` directly with `--gcc-toolchain` and the SDK absent from `PATH`.

| C applet, `-O2` | PE entry RVA | PE HIGHLOW sites | Preferred / relocated execution |
| --- | ---: | ---: | --- |
| GCC + GNU ld | `0x1348` | 209 | pass / pass |
| Clang + GNU ld | `0x1290` | 209 | pass / pass |
| Clang + LLD | `0x1270` | 209 | pass / pass |
| Clang + LLD, `--gc-sections` | `0x1270` | 185 | pass / pass |
| Thumb Clang + GNU ld | `0x1290` | 209 | pass / pass |
| Thumb Clang + LLD | `0x1270` | 209 | pass / pass |

All six C images used Arm EABI5 soft-float flags `0x05000200`. The GCC and Clang **objects** both reported Armv4T, two-byte `wchar_t` and small enums. GNU ld merges attributes; LLD retains the first attribute section (from the CRT here), so its final ELF lacks the latter two tags. `verify.py` checked the PE32 base, entry, RX/R/RW/R permissions, mapped bytes and sizes, TLS and unwind boundaries, and every HIGHLOW site against allocated ELF absolute relocations excluding undefined weak symbols. Corrupting `.rdata` permissions or removing a fixup failed verification as expected.

`run-applet.py` maps only the converted PE sections, using ELF symbols for observation. It starts at the PE entry with protocol v4 arguments on Unicorn's TI925T Arm model. Each image runs once at `0x400000` and once at `0x500000` with the original base unmapped and the incoming stack misaligned by four bytes. The real CRT, newlib and `libmuteki-osdep` run; only the four critical-section calls, `lmalloc` and `_lfree` are simulated. Heap memory starts nonzero so a missing TLS clear is observable. The probe checks its constructor, relocated data pointer, initialized and zero-filled TLS, and TLS writes. Changing the TLS initializer in a test PE caused `exit(2)`. The runner checks `argc`, the DOS path in `argv[0]`, stack alignment, exit, finalization, TLS cleanup and return to the caller.

The three `unwind.cpp` builds (G++ + GNU ld, Clang++ + GNU ld and Clang++ + LLD) also passed at both bases. The probe throws across a non-inlined frame, checks destructor execution and catches the value. The runner observes the SDK unwinder and catch routines. This brings the total to **18 successful PE executions**. These are single-thread tests, not a firmware or hardware run.

**GNU ld interworking regression:** without `--pic-veneer`, `__main_from_arm` contained an absolute Thumb address with no ELF relocation. Conversion and preferred-base execution passed, but rebased execution jumped to the unmapped old `main` with both GCC and Clang input. Clang now requests PIC veneers for final Besta links with either linker. When driving GNU ld through the SDK's GCC directly, use `-Wl,--pic-veneer` for mixed Arm/Thumb images.
