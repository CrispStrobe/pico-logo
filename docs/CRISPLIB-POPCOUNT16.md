# Count bits in a 16-bit word

Enable the CrispLib reporter `clpopcount16 high low` to count set bits in two bytes. Passing the high and low octets separately lets the same Logo source run on 16-bit machines. Each input ranges from 0 to 255. The result ranges from 0 to 16.

```logo
to litpixels :high :low
  output (clpopcount16 :high :low)
end
print litpixels 128 1
print litpixels 255 255
```

This prints `2` and `16`. For a numeric input outside the byte domain, the reporter returns `-1`. The interpreter and rich C99 profile also return `-1` for fractional inputs. A nonnumeric word raises a Logo input error. The compact compiler's usual integer rules apply when it reads literals and evaluates expressions.

## Build and run

Set `SDK` to the absolute path to [the CrispLib checkout used by CI](https://github.com/CrispStrobe/CrispLib/tree/972afdd73937260e0b833db3070386e8ebeb17fe).

```sh
cmake -S . -B build -DBUILD_FOR_HOST=ON -DCRISPLIB_POPCOUNT16_ROOT="$SDK"
cmake --build build --target logo logoc
build/logo "$SDK/tests/popcount16-logo/check.lgo"
build/logoc --target c89 "$SDK/tests/popcount16-logo/check.lgo" -o example.c
cc -std=c89 -pedantic-errors -I"$SDK" -I"$SDK/include" example.c "$SDK/c/core/popcount16.c" -lm -o example
./example
```

For the rich compiler, select `--target c99` and use `-std=c99`. Only applications that call the reporter need the provider object. Set `-DCRISPLIB_ROOT="$SDK"` alongside the population-count option to enable the CRC-16 reporters. The [composition fixture](https://github.com/CrispStrobe/CrispLib/blob/972afdd73937260e0b833db3070386e8ebeb17fe/tests/popcount16-logo/combined.lgo) feeds the count for `0xAA55` into CRC-16/CCITT-FALSE and prints the resulting bytes, `96` and `248`.

## Replay native and browser applications

```sh
python3 "$SDK/tools/test-popcount16-logo.py" --logo "$PWD"
```

The replay compares shared cases across the interpreter, compact C89 and rich C99. Supply `--ack-sdk /path/to/ack` for EM22 and EM44, `--i386-runner /path/to/qemu-i386` for Linux/i386 and `--cpm-runner /path/to/cpmemu --ack-boot /path/to/boot.s` for CP/M-80.

With Emscripten 4.0.23, Python Playwright and Chromium available, add `--emcc "$(command -v emcc)" --browser --chromium "$(command -v chromium)"`. This also builds rich Wasm applications, runs them under Node/WASI, and stages two interpreter packages with `scripts/build_wasm.py --with-crisplib-popcount16`. One package includes only the population counter. The other enables CRC-16 too. The replay checks their source hashes, extracts the packages with the CrispLib MIT notice, and runs the Logo programs in each browser worker.
