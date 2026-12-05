# Gregorian month lengths in Logo

With the CrispLib calendar provider enabled, `crispdaysinmonth year month` returns the number of days in the requested civil month. The proleptic Gregorian calendar applies the same leap-year rule before and after the historical reform. October 1582 has 31 days in this model. The input range is 1 through 9999 for years and 1 through 12 for months. Invalid numeric dates return zero. Nonnumeric words and lists cause normal Logo input errors. The rich interpreter and C99 reject fractional dates with zero. Compact C89 accepts integer expressions and diagnoses fractional literals when compiling.

```logo
print crispdaysinmonth 1900 2
print crispdaysinmonth 2000 2
print crispdaysinmonth 2025 4
print crispdaysinmonth 2025 13
```

The four lines print 28, 29, 30 and 0. The reporter reads no clock, locale or time zone.

## Build from source

From a CrispLogo checkout, stage the supplier and configure the host build.

```sh
git clone https://github.com/CrispStrobe/CrispLib.git ../CrispLib
git -C ../CrispLib checkout 5906b650edbe5d9e909283172a5dfd6a9977167a
sdk="$(cd ../CrispLib && pwd)"
cmake -S . -B build-calendar -DBUILD_FOR_HOST=ON -DCRISPLIB_CALENDAR_ROOT="$sdk"
cmake --build build-calendar --target logo logoc
build-calendar/logo "$sdk/tests/calendar-logo/check.lgo"
```

For a generated executable, link the provider source alongside the generated program. Select `--target c99` and `-std=c99` for rich C.

```sh
build-calendar/logoc --target c89 "$sdk/tests/calendar-logo/check.lgo" -o build-calendar/calendar.c
cc -std=c89 -pedantic-errors -I"$sdk" -I"$sdk/include" \
  build-calendar/calendar.c "$sdk/c/core/calendar.c" -lm -o build-calendar/calendar
build-calendar/calendar
```

## Browser qualification

The supplier replay stages the five calendar inputs and MIT license in a private checkout, builds with `--with-crisplib-calendar`, checks the source hashes, builds and verifies the distributable archive, and runs its extracted worker in Chromium. The archive includes the full CrispLib notice in its README. Run the following with Emscripten 4.0.23 active, Python Playwright installed, and a Chromium executable available.

```sh
python3 "$sdk/tools/test-calendar-logo.py" --logo "$PWD" \
  --emcc "$(command -v emcc)" --browser --chromium "$(command -v chromium)"
```

The replay also accepts `--ack-sdk` for EM22 and EM44. Supply `--i386-runner`, or `--cpm-runner` with `--ack-boot`, to execute the compact program on those targets.
