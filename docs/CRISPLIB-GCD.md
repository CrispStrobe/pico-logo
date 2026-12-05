# Greatest common divisor in Logo

Enable the CrispLib integration to use `crispgcd a b` in interpreted Logo and compiled applications. Both inputs must be whole numbers between 0 and 32767. A zero paired with a positive integer reports that integer. Two zeros report zero.

```logo
to commonfactor :width :height
  output (crispgcd :width :height)
end
print commonfactor 84 30
```

This prints `6`. Negative numbers report `-1`. The interpreter and rich C99 profile also report `-1` for fractional numbers or numbers above 32767. Ordinary nonnumeric words raise Logo input errors. The compact C89 profile checks its own integer bounds and rejects fractional or oversized literals during compilation.

## Build and run

Set `SDK` to an absolute path to a CrispLib checkout that supplies `c/core/gcd.c`.

```sh
cmake -S . -B build-gcd -DBUILD_FOR_HOST=ON -DCRISPLIB_GCD_ROOT="$SDK"
cmake --build build-gcd --target logo logoc
build-gcd/logo "$SDK/tests/gcd-logo/check.lgo"
build-gcd/logoc --target c89 "$SDK/tests/gcd-logo/check.lgo" -o example.c
cc -std=c89 -pedantic-errors -I"$SDK" -I"$SDK/include" example.c "$SDK/c/core/gcd.c" -lm -o example
./example
```

Use `--target c99` and `-std=c99` for the rich compiler. The provider is linked into generated programs that call the reporter.

## Replay

Run the shared conformance vectors, procedure fixture and diagnostic checks against the current checkout.

```sh
python3 "$SDK/tools/test-gcd-logo.py" --logo "$PWD"
```

Pass `--ack-sdk /path/to/ack` to run compact applications on EM22 and EM44. Add `--i386-runner /path/to/qemu-i386` for Linux/i386. Use `--cpm-runner /path/to/cpmemu --ack-boot /path/to/boot.s` for CP/M-80. For generated Wasm and the interpreted browser worker, install Emscripten 4.0.23, Chromium and Python Playwright, then run the replay with `--emcc "$(command -v emcc)" --browser --chromium "$(command -v chromium)"`. The replay builds and verifies two archives in temporary clones. The first includes GCD and its CrispLib MIT notice. The second also includes the CRC-16 provider. Feeding the GCD of 84 and 30 into CRC-16/CCITT-FALSE reports the high and low bytes 129 and 54 in the extracted worker, the host interpreter and the compiled profiles.
