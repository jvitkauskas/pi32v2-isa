# Using the LLVM toolchain

The pi32v2 toolchain is the LLVM fork ([LLVM.md](LLVM.md)) built as one package: `clang`, `ld.lld` and LLVM's
binary tools for the PI32V2 target only, statically linked, with compiler-rt's builtins, this repo's runtime, a C library (picolibc) and
a C++ library (libc++).
Nothing of JieLi's is needed to build firmware with it.

## Downloading it

[pi32v2-llvm's releases](https://github.com/jvitkauskas/pi32v2-llvm/releases) have the package built for Linux
x64 and arm64 (static executables), Windows x64 and macOS (Apple silicon and Intel), with `SHA256SUMS`. On
Windows there are no `pi32v2-` names: use `clang`, `ld.lld` and the `llvm-` tools.

In GitHub Actions, `.github/actions/setup-pi32v2` downloads the release for the runner, checks it against
`SHA256SUMS`, caches it and puts its `bin/` on `PATH` (`steps.<id>.outputs.path` is its directory):

```yaml
- uses: jvitkauskas/pi32v2-isa/.github/actions/setup-pi32v2@main
  with:
    version: pi32v2-23.1.8-5
```

The `setup-pi32v2` workflow checks the action on every runner it supports.

## Building the package

```sh
git clone --branch pi32v2 https://github.com/jvitkauskas/pi32v2-llvm.git LLVM
tools/llvm/package.sh LLVM BUILD /opt/pi32v2-llvm       # about an hour on 8 cores; PREFIX.tar.xz next to PREFIX
```

It needs CMake, Ninja, Meson, a C++ compiler and Python 3.12, and downloads picolibc; ccache and `ld.lld` are used when present. The tarball unpacks
anywhere: the tools find their headers and libraries relative to themselves. `PREFIX/VERSION` names the commits
it was built from.

| In the package | What |
| --- | --- |
| `bin/clang`, `bin/pi32v2-clang` | C compiler and assembler; the target is `pi32v2` by default |
| `bin/ld.lld`, `bin/pi32v2-ld` | the linker (JieLi's relocations, [LINKER.md](LINKER.md) section 3) |
| `bin/llvm-objdump`, `bin/pi32v2-objdump`, `llvm-readelf`, `llvm-nm`, `llvm-size`, `llvm-objcopy`, `llvm-ar`, `llvm-mc`, ... | binary tools |
| `lib/clang/23/lib/pi32v2/libclang_rt.builtins.a` | compiler-rt's builtins (soft float, 64-bit divide, ...) and the `__sync_*` atomics; the driver links it |
| `lib/clang/23/include` | clang's own headers (`stdint.h`, `stdarg.h`, ...) |
| `lib/clang-runtimes/pi32v2/include`, `include/c++/v1` | the C and C++ libraries' headers |
| `lib/clang-runtimes/pi32v2/lib`, `lib/fpu` | `libc.a`, `libm.a` and `libc++.a` (with libc++abi in it) without and with floating-point instructions; `-mcpu` chooses |

Firmware brings its own start-up code and linker script (`-nostartfiles`).

## As JieLi's toolchain

`tools/dropin/make_dropin.sh` builds a directory with the layout and tool names of JieLi's `/opt/jieli`, on these tools,
so that the AC79 SDK's Makefiles build with it ([DROPIN.md](DROPIN.md)).

## Compiling

```sh
pi32v2-clang -mcpu=ac791n -Os -ffreestanding -c main.c -o main.o
pi32v2-clang -mcpu=ac791n -c crt0.S -o crt0.o                      # assembly goes through the preprocessor
pi32v2-clang -mcpu=ac791n -nostartfiles -T app.ld crt0.o main.o -o app.elf
```

Firmware with a C library of its own (the AC79 SDK's newlib, say) puts that library's headers first with `-I` and
adds `-nolibc`; `-nostdlibinc` hides the package's headers.

- `-mcpu`: `generic` (no floating point unit), `r3` (JieLi's name for the AC79 core: the single-precision FPU)
  or `ac791n` (the FM-1's chip: as `r3`). Without it the compiler uses no float instructions, as JieLi's does.
- The C conventions are JieLi's ([ABI.md](ABI.md)), so objects mix with code built by JieLi's compiler.
- `__attribute__((interrupt))` makes an interrupt handler (saves what it uses, returns with `rti`); JieLi's
  `__builtin_pi32v2_*` (`cli`, `sti`, `csync`, `lockset`, `clz`, `uextra`, ...) are there
  ([COMPILER.md](COMPILER.md) section 3). `__builtin_pi32v2_popcount` is computed in software: the AC791N runs
  the `popcnt` instruction as a nop.
- `#include <pi32v2_copex.h>` (`-mcpu=ac791n`): `copex_sinf`, `copex_expf`, `copex_logf`, `copex_atan2f` and others by
  the chip's CORDIC instruction, 7 to 25 times as fast as `math.h`'s and good to about 22 bits; the builtin
  `__builtin_pi32v2_copex` gives all its modes ([COPEX.md](COPEX.md)). Or keep `sinf` and use `-ffast-math`
  ([below](#fast-math)).
- Atomics: `__atomic_*`/`__sync_*` up to 32 bits; read-modify-write operations mask interrupts and take the
  shared core lock, and so do all operations on larger types.
- The assembler takes JieLi's syntax ([ASSEMBLER.md](ASSEMBLER.md)); `pi32v2-objdump -d` prints it.

## Fast math

With `-mcpu=ac791n` and approximate functions allowed, `math.h`'s float functions are done by the chip's CORDIC
instruction ([COPEX.md](COPEX.md)), without a change to the program:

```sh
pi32v2-clang -mcpu=ac791n -Os -ffast-math ...                          # and all else that fast math means
pi32v2-clang -mcpu=ac791n -Os -fapprox-func -fno-math-errno ...        # this alone
```

| | Cycles | Exact | Error |
| --- | --- | --- | --- |
| `sinf`, `cosf` | 40, 36 | 322 | 1e-6; near a zero other than `sinf(0)`, 3e-7 absolute |
| `tanf` | 43 | 410 | 3e-6 up to 1.5 |
| `expf`, `exp2f`, `exp10f` | 36, 43, 55 | 170, 463, - | 3e-7 |
| `logf`, `log2f`, `log10f` | 47, 57, 58 | 151, -, 222 | 8e-7 |
| `powf` | 95 | 445 | 5e-7 (1 + \|y ln x\|) |
| `tanhf` | 48 | 261 | 1e-6 |
| `sqrtf` | 36 | 106 | 2e-7 |
| `hypotf` | 45 | 234 | 2e-7 |
| `atan2f` | 72 | 287 | 4e-7 |

(On the FM-1, the call included; the error relative to the result, the largest of 5000 arguments.) Every argument works,
infinities, NaNs and zeros too; a result too small for a normal number is 0. The error of `sinf`, `cosf` and `tanf` grows
with the angle, by about as much as the angle itself is rounded: 5e-6 at 100. `asinf`, `sinhf` and the others, and all
`double` functions, stay as they are.

`-fno-builtin` and `-ffreestanding` turn this off (then `sinf` is a function like any other); call `pi32v2_copex.h`'s
there. The functions are in `libclang_rt.builtins.a`, so they work with any C library.

## The C and C++ libraries

```sh
pi32v2-clang++ -mcpu=ac791n -Os -std=c++23 -fno-exceptions -ffunction-sections -fdata-sections -c main.cpp -o main.o
pi32v2-clang++ -mcpu=ac791n -nostartfiles -Wl,--gc-sections -T app.ld crt0.o main.o -o app.elf
```

[picolibc](https://github.com/picolibc/picolibc) is the C library, and LLVM's own libc++ the C++ one, up to C++23.
`examples/fm1-blink/morse.cpp` is a small application that uses them.

What the firmware provides, when something it uses needs it:

| For | Define |
| --- | --- |
| C++ objects outside functions, `__attribute__((constructor))` | `__init_array_start` and `__init_array_end` around `.init_array` in the linker script, and a start-up that calls each function in it (or picolibc's `__libc_init_array()`), after `.data` and `.bss` are set up: `examples/fm1-blink/fm1.ld` and `crt0.S` |
| `malloc`, `new`, containers | `__heap_start` and `__heap_end` in the linker script, or an `sbrk` |
| `abort`, `exit`, `assert`, and so most of libc++ | `_exit(int)` |
| `printf`, `std::cout`, `std::print` | `FILE *const stdout` (and `stdin`, `stderr`), made with picolibc's `FDEV_SETUP_STREAM` from a function that writes a character |
| `malloc` and `printf` from several tasks or both cores | the `__retarget_lock_*` functions of `sys/lock.h`; the defaults do nothing |

What is not there:

- **Exceptions.** Compile with `-fno-exceptions`: without it C++ code does not link (`__gxx_personality_v0`). Where
  the library would throw it calls `abort()`, silently; define `std::__libcpp_verbose_abort` to get the message.
- **Threads.** No `<thread>` or `std::mutex`, `thread_local` does not link, and libc++ takes the program to be
  single-threaded: the reference count of a `std::shared_ptr` is not atomic, and neither is the construction of a
  `static` in a function. Do not share these between tasks, interrupts or cores. `std::atomic` is safe there: up to
  32 bits it is a short call, and larger types are copied with interrupts masked.
- **Files** (`<fstream>`, `<filesystem>`), `std::random_device`, `std::chrono::steady_clock`, time zones.

`sqrtf` for `ac791n` uses the `copex` instruction and takes 106 cycles; it is exact.

Differences from a PC: `std::max_align_t`, and so what `malloc` returns, is aligned to 4 bytes ([ABI.md](ABI.md));
`isblank('\t')` is false through a C++ locale and in `std::regex`; `printf("%.17g")` prints the shortest digits that
read back as the same number.

What common things cost, linked with `--gc-sections` at `-Os` for `ac791n`, everything they need included:

| | Bytes |
| --- | --- |
| `std::vector<int>`, with `malloc` | 1660 |
| `std::map<int, std::string>` | 2310 |
| `std::function` and `std::shared_ptr` | 4440 |
| `printf`, with floating point | 6330 |
| `printf` linked with `-Wl,--defsym=vfprintf=__i_vfprintf` (integers only, no `long long`) | 1290 |
| `std::cout` | 91000 |
| `std::regex` | 110000 |
| `std::to_chars` of a `double` | 123000 |
| `std::format`, `std::print` | 252000 |

`-fno-c++-static-destructors` leaves out the destructors of global objects, which firmware never runs.

## An FM-1 application

`examples/fm1-blink` is a complete one: start-up code, a linker script for m-bootloader's layout (code from
0x02000120 in the flash window, data and stacks in RAM), a timer interrupt handled in C, and a second application in
C++. To make the `.fwsc` packages M-Flasher installs:

```sh
examples/fm1-blink/build.sh PREFIX/bin OUT                   # OUT/blink.fwsc, OUT/morse.fwsc
python3 tools/hwtest/fm1app.py app.fwsc --from-elf app.elf   # any application linked at 0x02000120
```

Before installing anything, take a backup with M-Flasher (`m-flasher backup`); `m-flasher restore` puts it back.
