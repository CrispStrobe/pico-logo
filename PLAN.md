# Pico Logo fork: portable Logo implementation plan

## Purpose and current state — 2026-12-05

The Pico Logo fork now lives at [CrispStrobe/CrispLogo](https://github.com/CrispStrobe/CrispLogo). Keep the upstream Pico Logo
identity, MIT notices, language reference, RP2350 presets and history. No new
repository is needed. The coordinated scope and acceptance criteria are in
[the portable Logo plan](docs/CRISPLOGO-PLAN.md); the upstream feature history
remains in [the roadmap](docs/roadmap.md).

The initial intake found one branch, `main`, at upstream
`9fc26ed547e9d5153a3cc8b415e81e6460536287`, and no open or historical fork PRs.
The existing host interpreter builds as C11 and executes arithmetic,
recursive procedures, dynamic scope and list processing. That baseline is a
text interpreter, not a desktop graphics runtime or a Logo compiler.

## CrispLib population count

`clpopcount16 high low` connects the two-byte population count to the host interpreter, both C compiler targets and the standalone browser interpreter. The [build and replay guide](docs/CRISPLIB-POPCOUNT16.md) includes the immutable supplier revision, compact guest routes and a CRC-16 composition example.

## Compiler target priorities

CL00.1 now has a [downloadable compact-console application for Linux x86-64](docs/qualification/receipts/2026-12-05-compact-linux/README.md).
Two builds reproduced its static ELF and four-file ZIP. The host compiler
and other generated applications still need their own linked-input reviews.

Use the [compiler target roadmap](docs/COMPILER-TARGETS.md) for the scoped
tasks and their definitions of done. [PR #34](https://github.com/CrispStrobe/CrispLogo/pull/34) cross-built
generated Hello for the offline Pico 2 using Arm GNU and ran Hello and Parcel
in the RP2040 simulator. The [CL11.3 Arm Clang qualification](docs/qualification/2026-12-05-pico2-arm-clang.md)
reproduces the reviewed Hello as a 20,716-byte RP2350 flash image. The linker
inventory covers startup, picolibc, compiler helpers and discarded inputs.
CL11.4 next requires physical Pico 2 runs of Parcel and Square. The [compact C89 qualification](docs/qualification/2026-12-04-compact.md)
covers Linux, full ACK EM44/EM22, Linux i386 under QEMU and two CP/M-80
applications. The [CP/M stack measurements](docs/qualification/2026-12-04-cpm-stack.md)
cover six console, recursion and expression programs at a 2,048-byte reservation. CL00.1 tracks the linked inputs and notices of a distributable
build. CL10.1–2 cover static JavaScript and local browser compilation.

[#24](https://github.com/CrispStrobe/pico-logo/pull/24) and
[#25](https://github.com/CrispStrobe/pico-logo/pull/25) are merged. The
C99 compiler runs the unchanged parcel game on scripted shelves and input,
and the [seeded stars drawing](docs/qualification/2026-12-05-compiled-stars.md) now executes from its archived procedure. The compact compiler shares
this frontend and selects its admitted operations separately. Its first four
target receipts landed in [#27](https://github.com/CrispStrobe/pico-logo/pull/27).

The [desktop qualification](docs/qualification/2026-12-04-desktop-arm64.md)
closes macOS ARM64 (CL11.1) and the Linux ARM64 cell of CL11.2. Both native
compilers reproduced the Linux x86-64 reference C byte for byte and executed
hello, a fractional drawing, a positioned failure and all four parcel replays.
[PR #44](https://github.com/CrispStrobe/CrispLogo/pull/44) adds the
[Windows x64 source build](docs/LOGO-COMPILER.md#windows-x64-source-build).
LLVM-MinGW cross-built the compiler and four C99 applications. The native
Windows job compares generated C with Linux and replays the compiler and
applications on Windows. The other open desktop cells are macOS Intel and
Windows ARM64.

## Delivery order

| ID | Scoped item | Status / next acceptance |
| --- | --- | --- |
| CL00 | Source, dependency and distribution admission | Initial Linux package implemented in PR #2. Fixed six-file inventory, MIT/BSD notices, original example and hashes; excluded inherited assets. The [device image review](docs/EXAMPLE-PROVENANCE.md) pins the programs staged for PicoCalc restore. The default distribution is the [twelve-file MIT source ZIP](docs/EXAMPLE-PROVENANCE.md#which-source-programs-may-ship). The board font and 430-entry native/firmware help table now come from original fork material. The eight-file Linux package and 23-file browser package include the [pinned palette and PCG notices](docs/qualification/2026-12-04-runtime-notices.md). UF2 distribution requires separate SDK, toolchain and wireless notice review. |
| CL01 | Native command-line execution | Initial Linux implementation in PR #2. File/eval/batch inputs, separate program input, nonzero failures and deterministic startup; 39 actual-process tests pass. See [host guide](docs/HOST-CLI.md). |
| CL02 | Portable host/session boundary | Initial Linux hosted session implementation in PR #4. Fresh serial runs, tagged callbacks, latched Stop, resource limits and cleanup; see [session contract](docs/HOST-SESSIONS.md) and [qualification](docs/qualification/2026-12-03-host-sessions.md). |
| CL03 | Browser/WASM interpreter | Initial standalone Linux Chromium scope qualified and merged in PR #5: 13/13 real-browser scenarios, pinned WASM and admitted package. See [receipt](docs/qualification/2026-12-04-browser.md) and [guide](docs/BROWSER-HARNESS.md). The [CL08 build](docs/qualification/2026-12-04-ple.md) passed the same 13 scenarios in Linux Chromium and Firefox. |
| CL04 | Brickwright Code and turtle integration | [Brickwright #2208](https://github.com/CrispStrobe/brickwright/pull/2208) pins the earlier supplier package. Refresh the consumer pin and notice inventory from the requalified supplier before distributing the browser runtime. Code/Controller integration follows reconciliation of active shared Code lanes. Authored source, import/export, examples, save/reopen and rendered Run/Stop remain consumer gates; no available profile is claimed. |
| CL05 | Source stepper/debugger | Planned. Procedure/source locations, step/continue/breakpoints and variable inspection, with cancellation and Code-tab acceptance. |
| CL06 | Native graphics and application bundles | Planned. SDL-based turtle/input/audio adapter and relocatable packages; qualify each OS/architecture separately. |
| CL07 | GPIO, sensors and robots | Planned. Capability-based host operations, simulator tests, then separately measured firmware/device paths. |
| CL08 | Dialect compatibility and corpus curation | [Upstream program review](docs/EXAMPLE-PROVENANCE.md) covers games, demos and samples. [PR #7](https://github.com/CrispStrobe/pico-logo/pull/7) repairs B110 title-line handling across the REPL, loader, editor, batch host and WASM. [PR #8](https://github.com/CrispStrobe/pico-logo/pull/8) admits three unchanged MIT PLE fixtures and repairs word-valued `FOR` bounds (B117). Two programs match their output oracles. The third has a documented `IFELSE` dialect exclusion. The [B90 repair](docs/qualification/2026-12-04-grouped-infix.md) preserves grouped arithmetic across deferred procedure calls. The [B119 repair](docs/qualification/2026-12-05-deferred-negation.md) preserves unary minus on returning reporters in stored procedures. Both C compiler profiles now accept this form. |
| CL09 | Standalone executable bundling | Planned. Package source plus interpreter with reproducible identity; distinguish bundling from Logo compilation. |
| CL10 | Logo-to-JavaScript compiler experiment | The [compiler pilot design](docs/LOGO-COMPILER.md) specifies a shared frontend, a static ES module and interpreter comparison fixtures. The C compiler now supplies the first shared, source-positioned tree. JavaScript emission and Node/browser comparisons remain open. |
| CL11 | Logo-to-C compiler experiment | `logoc` emits standalone C99. Four of eleven reviewed programs now compile unchanged: hello, square, stars and the complete [parcel game](docs/qualification/2026-12-04-compiled-parcel-game.md). The same application Wasm runs under Node/WASI and Linux Chromium, Firefox and WebKit workers. Four parcel transcripts cover balanced, uneven, invalid and EOF outcomes. Previous milestones cover [turtle drawing](docs/qualification/2026-12-04-compiler-square.md), [multiline blocks and ITEM](docs/qualification/2026-12-04-compiler-parcel.md) and [computed lists](docs/qualification/2026-12-04-compiler-computed-lists.md). The [stars replay](docs/qualification/2026-12-05-compiled-stars.md) checks 250 coloured edges and 50 pen-up moves. The [viewport replay](docs/qualification/2026-12-05-compiled-wrap.md) matches the 320 × 320 PicoCalc canvas and checks wrapped SVG strokes in three browser engines. |
| CL12 | Compact C89 and smaller targets | [PR #27](https://github.com/CrispStrobe/pico-logo/pull/27) implements CL12.1–4. The [executed profiles](docs/qualification/2026-12-04-compact.md) cover bounded integer and word programs. The console now peaks at 270 bytes. The [16-bit DOS qualification](docs/qualification/2026-12-05-compact-dos.md) covers the same console and range-error programs on three emulated CPU settings, with separate DOS output streams and guest exit codes. CL12.5 qualifies a per-image 2,048-byte reservation for [six CP/M programs](docs/qualification/2026-12-04-cpm-stack.md), including the depth error on a 17th call. |
| CL13 | Academy lessons and examples | Planned in Brickwright. Original or reviewed permissive material, executable examples and a progression from turtle geometry to recursion and robotics. |

## Interpreter input qualification

The CL01 file interpreter and CL03 packaged interpreter preserve a 255-byte
input word and report an error on oversized text. The [B123 receipt](docs/qualification/2026-12-05-readword.md)
covers caught-error recovery on chunked streams and the browser's separate
input limit. PRs [#50](https://github.com/CrispStrobe/CrispLogo/pull/50) and
[#51](https://github.com/CrispStrobe/CrispLogo/pull/51) track the
deferred-reporter and numeric-boundary changes independently.

[PR #58](https://github.com/CrispStrobe/CrispLogo/pull/58) builds on #52 to fix
B124. Native text reads now report a NUL at the read, advance through the bad
line and leave the next line available after a catch. The
[regression record](docs/qualification/2026-12-05-native-text-nul.md) covers
redirected files, stdin, the prompt, file commands and the counted Wasm ABI.

## Working sequence

1. Merge this scope and the corresponding Brickwright plan links before code.
2. Save each coherent implementation and evidence checkpoint to a remote
   feature branch; use ordinary guarded PR merges, preserving incoming work.
3. Implement CL01 and the minimum CL00 packaging boundary needed to make it
   useful; run the full native unit suite and focused process tests.
4. Update this plan with measured results and specific remaining work. Advance
   only the stages for which the next acceptance criterion can be demonstrated.

The original host silently succeeds after Logo errors and incomplete input,
and implicitly loads `/Logo/startup`. CL01's explicit modes make automation
failures observable while retaining the existing no-argument REPL behavior. Existing
[interpreter defects](docs/bugs.md) stay visible and are not represented as
solved by a new command-line wrapper.

## First implementation checkpoint — 2026-12-03

[PR #2](https://github.com/CrispStrobe/pico-logo/pull/2) contains the native
batch interface and minimal package. The first remote checkpoint is
`6e55fd87b403dde60ef3b6c4402ad16bbd4cfe7b`; follow-up commits add final
verification, documentation and CI. The original source passed all 88 native
CTest targets and four REPL golden cases before changes. The independent CLI
suite fails on that original executable and passes on the new host. Eleven
package tests pass, including actual extraction, relocation and execution,
and refusals for altered or unapproved files. The full combined suite passes
88/88 native targets, 39/39 CLI tests, 11/11 package tests and all four golden
cases. Exact source/package identities, normalized logs and the absence of a
hosted CI result are recorded in the
[qualification evidence](docs/qualification/2026-12-03-portable-host.md).

The host package contains a Linux x86-64 ELF executable and requires the
host's loader, libc and libm; these are not bundled. No static-runtime,
minimum-glibc, Windows/macOS, graphics, firmware-execution or browser claim
follows from these Linux results. The later CL02 hosted-session and CL03
standalone-browser checkpoints are recorded below. Brickwright consumer
qualification remains separate.

## Numeric input and indexing — 2026-12-05

The [numeric conversion qualification](docs/qualification/2026-12-05-numeric-boundaries.md)
covers two CL08/CL11 defects. The interpreter and full C99 applications now
agree on long negative exponents and on invalid indices passed to `ITEM`.
The next recorded input discrepancy is [B123](docs/bugs.md#b123--readword-can-return-an-empty-word-for-oversized-input),
where the interpreter loses a `READWORD` line over 255 bytes.

## Cross-repository boundaries

- [Brickwright's Logo plan](https://github.com/CrispStrobe/brickwright/blob/main/docs/LOGO-LANGUAGE-PLAN.md)
  owns consumer/UI work and keeps the existing optional Berkeley Logo guest
  separate from this permissive runtime.
- CrispBASIC, Cowgol and ACK retain their existing plans and owners. Future
  build/package contracts may be reused after qualification; this work does not
  add a Logo front end to any of them by implication.
- The existing private Logo research corpus is an input inventory, not a
  distributable asset collection or an executed conformance result.

## Hosted sessions checkpoint — 2026-12-03

[PR #4](https://github.com/CrispStrobe/pico-logo/pull/4) adds the reusable
`logo_session` C11 target and routes the existing explicit CLI modes through
it. Each run initializes a fresh interpreter workspace; callbacks carry a
session-local run ID, and a latched Stop survives `catch "error`. The host
supplies input, time/randomness, optional storage and turtle operations
through the existing device interfaces. Output-byte, cooperative-poll and
elapsed-time limits are explicit. Active or nested execution is refused.

The 18 same-process tests exercise repeated runs without the old test
scaffold's automatic resets. They check state isolation, errors, empty
infinite loops, caught Stop, stale IDs, reentry refusal, clocks, input,
turtle callbacks, bounded output and file cleanup. The implementation also
fixes missing cancellation polls for empty loops (B111), missing storage
capability checks (B112), and negative `readchars` results (B113).

The [qualification receipt](docs/qualification/2026-12-03-host-sessions.md)
binds execution to remote source `85c19ea8342c0f9b31285ab151e50d611fc4b50a`
and records the full native/CLI/package checks, focused sanitizers and
meaningful negative controls. Initial work was interrupted by an execution
host outage; the code was recovered from GitHub checkpoints and execution
was replayed after recovery. Draft status during that interruption is not a
completed acceptance claim.

This is a synchronous, serial hosted contract. Device callbacks must return
for cooperative Stop to progress. CL03 separately qualifies parent-owned
worker Stop/restart, disposal and stale-message refusal as recorded below. Core
caches remain process-lived; no complete heap reclamation, reentrancy,
rendered desktop graphics, new firmware target or compiler is claimed.

## Long-running interpreter sessions

The [B93 pressure replay](docs/qualification/2026-12-05-repeat-literal-cells.md)
covers a workspace holding a 25,000-element list while it evaluates 5,000
separately parsed `REPEAT` commands. The file host, REPL and packaged
Chromium worker retain the list. Direct literal bodies return their outer
cells when execution finishes. Lists saved by a program continue to use the
ordinary workspace lifetime and explicit `RECYCLE`.

## Standalone browser qualification — 2026-12-04

[PR #5](https://github.com/CrispStrobe/pico-logo/pull/5) is merged at
`d6e62de4f5109a927fb688609970e2d33e9766ff`. Hosted qualification of clean
source `7b9519e3cd0ae07a7d1cd9ec80775d30af6254b4` passed all **13 real-browser
scenarios** in Linux Chromium 151.0.7922.34. The package was extracted and
relocated through spaces and Unicode before execution. The recorded scenarios
cover actual worker/WASM execution, source errors and input, turtle coordinates
and rendered pixels, occupied-loop Stop/restart, disposal, stale callbacks,
four independent budgets, harness navigation and missing-WASM diagnostics.

The [source and artifact receipt](docs/qualification/2026-12-04-browser.md)
preserves the hosted report, screenshot, logs and digest of the withdrawn 176,423-byte archive.
Both clean builds matched; 58 Node cases and 18 browser-package tests passed.
All five ordinary CI jobs passed on a synthetic merge with the same tree as
the tested head and final merge, including 89 native CTest targets, 39 CLI
tests, 11 native package tests and four golden cases. The earlier blocked
local-browser attempt remains in its historical receipt.

This closes the initial CL03 standalone scope: a single-turtle window-mode
runtime served from local HTTP with all package requests local. It does not
qualify Firefox, Safari, installed PWA/offline caching, native desktop graphics
or physical board execution. Brickwright's earlier documentation PR #2198 is
also merged. Brickwright has since admitted the exact package in #2208. Its shared Code UI,
persistence and Controller journey still require their own qualification.
