# Plan: sci-calc

Check commands (`build.bat` is created in slice 1):
- build: `build.bat` (`tcc -Wall -Werror`, no `-fgoto`; also the lint and type check)
- test: `build.bat test`
- run: `build\sci-calc.exe`

Every slice keeps build and test green, including the leak check once values exist.

## Slice 1: Skeleton — done
Proof: 4 `.calc` tests pass; real run shows `1 + 2 * 3` → `7` and a positioned error.
Goal: type `1 + 2 * 3` in the window and see `7` in history.
Proves it: `.calc` tests for arithmetic and one positioned syntax error; real run.
Touches: build.bat, syntax, eval, engine, ui, tests/runner.c
Risk: thread-to-window message handoff.

## Slice 2: Functions — done
Proof: 13 tests pass with zero leaked objects; in the app an endless tail call is stopped by Esc and by the Stop command (a physical click on Stop is not automated).
Goal: define variables and functions with `if`, `let`, recursion; stop a long run.
Proves it: tests for recursion, tail calls, "too deep", nesting limit, leak count zero;
Stop button halts an endless tail call.
Touches: syntax, eval, engine, ui
Risk: reference counting with tail calls.

## Slice 3: Plot — done
Proof: vtable asserts build; `plot_test.c` checks sample values; screenshots of `plot(sin,-pi,pi)` before and after keyboard zoom and pan. Wheel and drag are not automated.
Goal: `plot(f, a, b)` draws in a Direct2D panel; zoom and pan resample.
Proves it: vtable `static_assert`s build; test of sample values; screenshot of
`plot(sin, -pi, pi)` after zoom.
Touches: math (pi, sin, cos), engine, ui plot panel, COM declarations, `.def` files
Risk: hand-written COM declarations (highest in the project).

## Slice 4: Lists and libraries — done
Proof: tests cover lambdas, closures, lists, import (nested, circular, missing, errors), memory cap and nesting limits, with zero leaks.
Goal: lambdas, closures, strings, lists, `map`/`filter`/`fold`/`range`, `import`.
Proves it: tests including importing a user file, circular and missing import,
memory cap and nested-data limit.
Touches: syntax, eval
Risk: releasing captured values correctly.

## Slice 5: Scientific basics — done
Proof: `tests/scientific.calc` checks built-ins and both libraries to 1e-9.
Goal: trig, hyperbolic, exp/log, roots, gamma, constants, combinatorics, statistics.
Proves it: known-value tests (relative error 1e-9) for built-ins and `lib/*.calc`.
Touches: math, lib
Risk: C runtime accuracy for gamma.

## Slice 6: Numerical methods — done
Proof: `tests/numeric.calc` checks known values (ODE 1e-6); tests for no convergence.
Goal: `solve`, `deriv`, `integrate`, `ode`.
Proves it: known-value tests (ODE 1e-6); no-convergence error test.
Touches: math, lib
Risk: choosing tolerances that meet the error targets.

## Slice 7: Decimal — done
Proof: `tests/decimal*.calc` cover exactness and each mix rule.
Goal: `1.5d` literals, decimal arithmetic, `sqrt`, `real(x)`, the mix rules.
Proves it: `0.1d + 0.2d == 0.3d` true, `0.1 + 0.2 == 0.3` false, one test per mix rule.
Touches: syntax, eval, third_party/tcc_decimal.h
Risk: header and `libtcc1.a` mismatch.

## Slice 8: Complex and matrices — done
Proof: `tests/complex*.calc`, `tests/matrices.calc` and the singular, shape and ragged error tests.
Goal: complex arithmetic and functions; matrix ops, determinant, inverse, linear solve.
Proves it: known-value tests; singular matrix error.
Touches: syntax, eval, math
Risk: slice size; split into two if over about 300 lines.

## Slice 9: Library editor — done
Proof: real run: open, save, run and import `mylib.calc`; a read-only file shows a message and leaves no temp file; the Save As dialog opens.
Goal: write, open, save and run `.calc` files in the app.
Proves it: real run of the student flow; save failure shows a message.
Touches: ui
Risk: hand-declared file dialog structures.

## Slice 10: Themes and finish — done
Proof: the three spec flows in both themes (`docs/screenshots/`); Up recalls earlier input; a failing run selects the line in the editor.
Goal: dark and light themes, DPI scaling, keyboard history, error highlighting of
the failing line.
Proves it: screenshots of the three spec flows in both themes.
Touches: ui
Risk: dark mode for native controls on Windows 10.
