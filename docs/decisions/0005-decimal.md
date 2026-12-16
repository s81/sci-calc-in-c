# 0005: Decimal through tcc_decimal.h, no silent rounding
Status: accepted — 2026-12-16
Context: the installed `C:\tcc-win\include` lacks `tcc_decimal.h`, although
`libtcc1.a` has the functions. Mixing decimal and double can silently lose exactness.
Decision: copy the header from tcc-win commit 58c5034 into `third_party/`. Mix
rules are in design.md: fractional double with decimal is an error.
Why not the others: converting to double loses exactness unnoticed; converting
`0.1` to decimal copies its binary error.
Cost: users write `d` on fractional literals; the header must match the installed compiler.
