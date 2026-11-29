# decNumber

The files of this directory are IBM's **decNumber 3.68**, the reference implementation of the General Decimal
Arithmetic specification (IEEE 754-2008 decimal arithmetic), by Mike Cowlishaw. They are kept exactly as IBM
published them: not renamed, not reformatted, not edited (`.clang-format` here keeps a formatter off them,
`.gitattributes` keeps their line endings).

- Source: the ICU package `decNumber-icu-368.zip` from <http://speleotrove.com/decimal/>, SHA-256
  `14ec2cf30b58758493a7661b78b80abfb281652b61a425b85cda83173518fe25`. The GCC copy (`libdecnumber`) is not used:
  it is under the GPL.
- Licence: the ICU licence, a permissive one; the text is in [ICU-license.html](ICU-license.html) and
  [LICENSE.md](LICENSE.md).
- Taken from the package: `decNumber.c`, `decNumber.h`, `decNumberLocal.h`, `decContext.c`, `decContext.h` (the
  core: add, subtract, multiply, divide, compare, round, convert to and from strings, and ln, exp, power, square
  root). Not taken: the fixed-size formats (decSingle, decDouble, decQuad, decimal32/64/128), decPacked, the examples.

## Settings

`DECNUMDIGITS` (the digits a `decNumber` holds) and `DECBUFFER` (the size basis of the working buffers the library
keeps on the stack) are compile-time settings, and they have to be the same in every file that includes
`decNumber.h`: they are in [decnumber_config.h](decnumber_config.h), nowhere else. The firmware's code includes that
file and never `decNumber.h` directly; the Makefile forces it in before the library's own files (`-include`), which
cannot include it themselves.

- `DECNUMDIGITS 34`: the precision of IEEE 754's decimal128.
- `DECBUFFER 50`: the precision plus the extra working digits of ln, exp and power (about 10; more for a power with
  a long integer exponent).

## No heap

The library keeps its working numbers on the stack and calls `malloc()` only when one would not fit there. With
these settings nothing the firmware asks of it gets there. There is no heap (`hal/newlib.c`: `malloc()` fails), so
if something ever did, the operation would come back with the status `DEC_Insufficient_storage` instead of
corrupting memory.

## What it costs (CK803S, `-O2`, `--gc-sections`)

- Flash: 12.6 KB for the four operations, the comparisons and the string conversions; 14.2 KB with the square root,
  17.8 KB with log10, 19.4 KB with exp, ln and power too. What nothing calls is left out by the linker.
- Stack (the frames of the deepest chain, plus the saved registers of its calls): about 0.9 KB for the four
  operations, 1.3 KB for the square root, 2.3 KB for log10 and for power (ln and exp work at a wider precision).

The calculator (`app/calculator_core.c`) is its user.
