# Spec: sci-calc

## Problem
Engineers and students outgrow button calculators: they need to define their own
functions, solve and plot them, and keep them as reusable libraries, without
installing a large maths package.

## Goals
1. A small functional language: numbers, booleans, strings, lists; named functions,
   lambdas, closures, recursion, `if`, `let`, `map`/`filter`/`fold`, `import`.
   Dynamic types, no mutation.
2. Errors (syntax, unknown name, wrong type, recursion too deep) show a message with
   line and column; the app never crashes, and a running evaluation can be stopped.
3. Numbers are binary doubles by default; `1.5d` is decimal128 (`0.1d + 0.2d == 0.3d`).
4. Scientific basics: trig, hyperbolic, exp/log, roots, gamma/factorial, constants,
   combinatorics, statistics.
5. Numerical methods: solve f(x)=0, derivative, integral, first-order ODE, plot f(x).
6. Complex numbers, matrices and linear systems.
7. A math library shipped as `.calc` files, written in the language wherever a
   built-in is not needed; users can write and import their own.
8. Native Windows UI (Direct2D/DirectWrite), dark and light: input with history of
   results, library file editor (open/save), plot panel with zoom and pan.
9. Written in C23 for tcc-win: builds without `-fgoto`, and uses `[[owner]]`/`[[borrow]]`
   on single-owner resources (files, buffers, COM objects).

## Non-goals
- Static types, symbolic algebra, mutation/imperative loops.
- 3D or parametric plots, units, autocomplete, syntax highlighting.
- Installer, auto-update, non-Windows or non-x86_64 builds.
- Ownership-checking of shared runtime values (the checker cannot track them).

## Users and main flows
- Engineer: types `f(x) = x^2 - 2` → `solve(f, 1)` → sees 1.41421356... in history.
- Engineer: `plot(sin, -pi, pi)` → graph appears → zooms and pans.
- Student: writes functions in the editor → saves `mylib.calc` → `import "mylib.calc"`.

## Success checks
- Goal 1: language test suite (`.calc` input, expected output) passes.
- Goal 2: error tests give the expected message and position; `f(x) = 1 + f(x); f(1)`
  returns a "too deep" error; an endless tail call can be stopped from the UI.
- Goal 3: test `0.1d + 0.2d == 0.3d` is true and `0.1 + 0.2 == 0.3` is false.
- Goals 4–6: tests against known values (relative error 1e-9; ODE 1e-6).
- Goal 7: shipped libraries load and their tests pass; a test imports a user file.
- Goal 8: demo of the three flows above, with screenshots in both themes.
- Goal 9: one build script builds with `tcc.exe`, no `-fgoto`, no warnings.

## Limits
- Toolchain: tcc-win 1.1.0 (`C:\tcc-win\tcc.exe`), C23, x86_64 Windows 10+.
- No third-party libraries. tcc-win ships no Direct2D/DirectWrite headers, so the
  project declares the COM interfaces it uses (factory creation verified to work).
- Single exe plus the `.calc` library folder. No network. No deadline.
- Decimal is scalar `+ - * /` and `sqrt` only; other functions, plots, complex and
  matrices use doubles.

## Words
- Session: the definitions and history of one running app.
- Built-in: a function implemented in C.
- Library: a `.calc` file of definitions, loaded with `import`.
- Plot: the graph of one or more functions of one variable.

## Open questions
