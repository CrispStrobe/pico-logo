# Lowercase hexadecimal encoding in Logo

Configure the optional host interpreter and compiler with
`-DCRISPLIB_HEX_ENCODE_ROOT=/path/to/CrispLib`. Both reporters take two
integer inputs. A request holds up to 63 bytes and produces up to 126 ASCII
codes. Capacity counts output characters. The result has no prefix or terminator.

```logo
make "r clhexeput 0 175
print clhexeread 1 (0 - 1)
print clhexeread 2 (0 - 1)
print char clhexeread 2 0
print char clhexeread 2 1
```

The four lines print `-2`, `2`, `a` and `f`. An offset of zero starts
a fresh request. Append bytes at consecutive offsets. Use
`clhexeput (0 - 1) 0` to start an empty request. A successful put returns
zero. Field `-1` returns the encoded length, and fields from zero read the
output in order. Retry a short read with a larger capacity. A successful read
finishes the request and allows repeated reads. Start at offset zero before
staging another input.

| Result | Meaning |
| --- | --- |
| `-1` | Invalid input byte |
| `-2` | Insufficient output capacity |
| `-3` | Field lies past the encoded text inside the supported field range |
| `-4` | Invalid index, capacity, field range or request state |

For generated C99 and compact C89 programs, add the SDK root and its
`include/` directory to the compiler include path and link
`c/core/hex_encode.c`. Enable the existing decoder separately with
`-DCRISPLIB_HEX_ROOT=/path/to/CrispLib` to pass pairs of returned ASCII codes
to `clhexpair`.

For the browser worker, stage `c/core/hex_encode.c`,
`include/crisp/{hex_encode,types}.h`, `bindings/logo/hex_encode-interpreter.c`,
`bindings/logo/hex_encode-number.h`, `bindings/shared/hex_encode-stage.h`
and the SDK `LICENSE` at the same relative paths under `core/crisplib/`.
Run `scripts/build_wasm.py --with-crisplib-hex-encode`, then use the normal
browser packager. The package includes the CrispLib MIT notice.

[SDK contract, fixtures and replay](https://github.com/CrispStrobe/CrispLib/tree/fa315a87b0fbc9b9bf22ec019b73e8a5fa84a62f)

## Qualification

Fourteen standalone programs ran through the native interpreter, generated
C99, compact C89, Node/WASI and ACK EM22, EM44, Linux i386 and CP/M-80.
The same eight paths also passed the encoder-to-decoder round trip. Its
output was `2, 97, 102, 175`. The packaged interpreter ran the fourteen
programs, a nonnumeric-input diagnostic and the round trip in Chromium
151.0.7922.34. The limit case encodes 63 copies of 255, retries a
125-character destination at capacity 126 and reads the final `f`.
