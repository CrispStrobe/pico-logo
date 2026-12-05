# CrispLogo

CrispLogo is a portable Logo interpreter and compiler derived from [Blair Leduc’s Pico Logo](https://github.com/BlairLeduc/pico-logo) for the PicoCalc. You can draw with a turtle in a browser, run Logo files from a shell, or compile a program into a standalone application. The PicoCalc edition puts the editor, turtle graphics, sound and filesystem on the handheld itself.

This fork lives at **`CrispStrobe/CrispLogo`**. Its interpreter is `logo` and its compiler is `logoc`. The language follows the Pico Logo dialect, modeled on Apple Logo II. The [Pico Logo Reference](reference/Pico_Logo_Reference.md) documents the interpreter’s commands. Each compiler target supports a defined subset.

## Draw in a browser

[Download the browser interpreter](https://raw.githubusercontent.com/CrispStrobe/pico-logo/f5fa0f97c2a985d1ff8194f12e88bf17c5a650b4/docs/qualification/receipts/2026-12-04-distribution/pico-logo-browser.tar.gz). Extract it and start a local server from the directory containing the download.

```sh
mkdir crisplogo-browser
tar -xzf pico-logo-browser.tar.gz -C crisplogo-browser
python3 -m http.server 8000 --bind 127.0.0.1 --directory crisplogo-browser
```

Open [the local editor](http://127.0.0.1:8000/) and select **Run**. The starter program draws a square with four 80-unit sides. To turn that square into a spiral, enter the following program in the editor or at the PicoCalc prompt.

```logo
clearscreen
repeat 220 [forward repcount right 88]
```

![A square spiral drawn by the PicoCalc turtle](assets/sqiral.png)

`repcount` gives the current iteration, so the turtle moves one unit farther each time. The 88-degree turn rotates each new side slightly away from a right angle. In the browser, the interpreter runs in a WebAssembly worker. **Stop** can interrupt a busy loop, and the next run starts with a fresh workspace. [Browser guide](docs/BROWSER-HARNESS.md) · [Verified downloads and checksums](https://github.com/CrispStrobe/pico-logo/blob/f5fa0f97c2a985d1ff8194f12e88bf17c5a650b4/docs/qualification/receipts/2026-12-04-distribution/README.md)

## Run Logo from a shell

On Linux x86-64, you can [download and run a compiled Logo example](docs/qualification/receipts/2026-12-05-compact-linux/README.md) with no compiler or Logo installation.

The Linux host build uses Clang, CMake, Ninja and Python 3. Run these commands from the repository root.

```sh
cmake --preset=host -DCMAKE_C_COMPILER=clang
cmake --build --preset=host --target logo logoc
./build-host/logo --eval 'print sum 20 22'
./build-host/logo examples/portable/hello.lgo
```

The expression prints `42`. The example file prints `Hello from Pico Logo`. Run `./build-host/logo` on its own for the interactive prompt. The native CLI is text-only. File and batch runs send uncaught errors to stderr and return a nonzero exit status. Applications embedding the C11 interpreter can use `logo_session` for input, output, cancellation and optional turtle callbacks. [CLI guide](docs/HOST-CLI.md) · [Embedding guide](docs/HOST-SESSIONS.md)

## Compile a Logo program

Compile the same hello file and run it as a native executable.

```sh
./build-host/logoc examples/portable/hello.lgo -o hello.c
clang -std=c99 -O2 hello.c -lm -o hello
./hello
```

For the C targets, `logoc` translates each Logo procedure into a C function. The executable runs without a Logo interpreter. Choose a target according to the operations your program uses.

| Target | Language and execution |
| --- | --- |
| **C99** (default) | Procedures, dynamically scoped variables, words, lists and single-turtle drawing through host callbacks. The reviewed hello, square, [seeded stars drawing](docs/qualification/2026-12-05-compiled-stars.md) and interactive parcel game compile directly from their archived source. The compiler and its C99 applications run natively on [macOS ARM64, Linux ARM64 and Linux x86-64](docs/qualification/2026-12-04-desktop-arm64.md). Generated applications also run as standalone WebAssembly under Node/WASI and in Chromium, Firefox and WebKit workers. [Compiler guide and SVG example](docs/LOGO-COMPILER.md) · [Parcel transcripts](docs/qualification/2026-12-04-compiled-parcel-game.md) |
| **JavaScript** (`--target js`) | A standalone ES module for Node and browsers. The shipped Hello and Square examples run unchanged. The profile covers dynamic scope, binary32 arithmetic, literal lists, word and list predicates, and single-turtle drawing. [Compile Hello and run it in Node](docs/LOGO-COMPILER.md#export-a-standalone-javascript-module) · [Browser results](docs/qualification/2026-12-05-static-javascript.md) |
| **Compact C89** (`--target c89`) | A console subset with procedures, words and checked integers from −32767 through 32767. Through the Amsterdam Compiler Kit (ACK), the test programs ran on the full EM44 and EM22 interpreters, on Linux/i386 under QEMU, and as CP/M-80 executables in an 8080 emulator. Two programs also ran as [16-bit DOS COM files](docs/qualification/2026-12-05-compact-dos.md) under the 8086, 80186 and 286 settings of DOSBox-X. The CP/M console example occupies 13,738 bytes on disk and uses 270 bytes of stack. A per-program stack reservation of 2,048 bytes also covers the tested 16-call recursion and its depth-error path. [Build the compact example](docs/COMPACT-C89.md) · [CP/M measurements](docs/qualification/2026-12-04-cpm-stack.md) |

## Use a PicoCalc

The firmware interpreter runs on a PicoCalc fitted with a Raspberry Pi Pico 2, Raspberry Pi Pico 2 W or Pimoroni Pico Plus 2 W. From the board prompt you can edit procedures, draw with up to eight turtles, play sound and save your work. The wireless boards also support network commands.

To install the fork on a device, follow the [firmware build instructions](CONTRIBUTING.md) and the [installation chapter](reference/Pico_Logo_Reference.md#installation). Choose the UF2 for the board inside your PicoCalc. The separate `logo.img` supplies the curated filesystem. Restoring it replaces the current internal filesystem, so save any programs you want to keep first.

## Examples, development and licensing

- [Download the example sources](docs/qualification/receipts/2026-12-04-mit-source/pico-logo-example-sources.zip) for eleven reviewed Logo programs and their MIT notice. Run `./dist.sh` to reproduce the ZIP. The [example inventory](docs/EXAMPLE-PROVENANCE.md) describes the collection and the optional Turtle Trails game.
- [Build and contribute](CONTRIBUTING.md) or read the [project plan](PLAN.md) and [compiler target roadmap](docs/COMPILER-TARGETS.md). Brickwright integration, Logo source stepping and generated Pico firmware have their own milestones. The existing PicoCalc firmware runs the interpreter.
- Blair Leduc created Pico Logo. CrispStrobe maintains this portable fork. The [MIT license](LICENSE) carries the upstream copyright and permission notice. Native, browser and board builds have additional component notices, including those for the wireless firmware. See the [runtime and board dependency inventory](docs/EXAMPLE-PROVENANCE.md#runtime-and-board-dependencies).

Raspberry Pi is a trademark of Raspberry Pi Ltd.

### Bounded Base64 decoding

Set `CRISPLIB_BASE64_ROOT` to a matching CrispLib checkout when configuring the host CMake build. This enables `clb64put index byte` and `clb64read capacity field` in the interpreter and the C99/C89 compilers. Link generated programs with CrispLib's `c/core/base64.c`, with the SDK root and its `include` directory on the include path. The browser build accepts `--with-crisplib-base64` when the reviewed sources are installed under `core/crisplib`.

Stage up to 124 ASCII codes at consecutive indices from zero. Read field −1 for the output length or a zero-based index for a decoded byte. A capacity of 0 through 93 is valid. Index zero starts a new input, and `clb64put (0 - 1) 0` starts an empty one. Each program begins with an empty buffer. For example, staging the four codes 81, 81, 61, 61 (`QQ==`) makes `clb64read 1 0` report 65. The [CrispLib guide](https://github.com/CrispStrobe/CrispLib/blob/work/base64-consumers/docs/base64-basic-logo.md) describes return codes and includes runnable programs for both languages.

### CRC-8/SMBUS

`crispcrc8 state octet` updates an eight-bit checksum with one byte.
Initialize the state to zero and pass the result into the next call. For
example, `print crispcrc8 0 65` prints 192 for the ASCII letter A. The
host interpreter, both C compiler profiles and the optional browser
runtime support this reporter. See the [build instructions and complete
check string](docs/LOGO-COMPILER.md#crc-8smbus).
