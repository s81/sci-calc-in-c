# Design: sci-calc

## Shape
One exe, two threads, no dependencies. A core library of plain C (no Windows UI)
and a UI that talks to it only through `engine.h`.

```mermaid
graph LR
  ui[ui: window, input, history, editor, plot] -->|requests| engine[engine: worker thread]
  engine -->|result messages| ui
  engine --> eval[eval: values, session]
  eval --> syntax[syntax: lexer, parser]
  math[math: built-ins, numerics] -->|registers into| eval
  lib[lib/*.calc] -.loaded by import.-> eval
  runner[test runner: console] --> eval
```

## Modules
| Module | Job (one line) | Interface | Owns data |
|---|---|---|---|
| `src/syntax` | Source text to AST or a positioned error | `parse(source) -> Program \| Error` | AST |
| `src/eval` | Run programs: values, operators, closures, `map`/`filter`/`fold`, `import` | `session_new/free/run/call/cancel/register` | Session, values |
| `src/math` | Named maths built-ins and numerical methods | `math_register(session)` | nothing |
| `lib/` | Math library written in the language | `import "name.calc"` | nothing |
| `src/engine` | Own the session on a worker thread; queue requests, return results | `engine.h`: `eval`, `resample`, `stop`, `shutdown` | request queue, live plots |
| `src/ui` | Win32 window, theme, input, history, editor, plot panel | `main` | window state, documents |
| `tests/runner.c` | Run `.calc` tests and compare output | command line | nothing |

`engine` exists only so a long evaluation cannot freeze the window.

## Language
```
# comment
f(x) = x^2 - 2
g = x -> x + 1
h(n) = if n <= 1 then 1 else n * h(n - 1)
area(r) = let a = r^2 in pi * a
map(g, [1, 2, 3]);  fold((a, b) -> a + b, 0, range(1, 10))
import "stats.calc"
```
Statements end at a newline or `;`. A newline inside brackets or after an
operator continues the statement. Literals: `1.5`, `1.5d`, `2i`, `"text"`.
Matrices: `matrix([[1,2],[3,4]])`. Top-level names may be redefined; `let` is not
recursive; globals are looked up by name when a function runs.

## Data
- Value: tagged struct. Double, bool, complex and decimal128 are stored inline;
  string, list, matrix and closure are reference-counted and immutable.
- Session: global name table and the set of imported files.
- Files: `.calc` text (UTF-8). `import` searches the importing file's folder, then
  `lib/` next to the exe. Each file loads once per run, so importing again picks up edits. History is not saved.

## Number rules
| Operands | Result |
|---|---|
| double, double | double |
| decimal, decimal | decimal |
| decimal, whole double (magnitude up to 2^53) | decimal |
| decimal, fractional double | error: write `0.5d` or `real(x)` |
| complex with double or decimal | complex (doubles) |
| matrix with scalar or matrix | matrix of doubles; matrices are real only |
| decimal in `sin`, `log`, plot and other functions except `sqrt`, `abs` | double |

Ordering (`<`) on complex numbers is an error.

## Main flows
- Solve: input -> `engine eval` -> worker runs `solve(f, 1)` -> result text posted -> history.
- Plot: `plot(sin, -pi, pi)` returns a plot value -> engine keeps it and posts
  samples -> panel draws. Zoom or pan -> `resample(id, x0, x1, width)` -> new samples.
- Library: editor saves `mylib.calc` -> `import "mylib.calc"` -> names are defined.

## Failure plan
| What fails | What we do |
|---|---|
| Syntax, name or type error | Message with file, line, column; session unchanged by that statement |
| Recursion too deep (non-tail) | Depth limit error, well before the 256 MB worker stack ends |
| Deeply nested source or data | Parser and value nesting limit of 1000, then error |
| Endless tail recursion, huge loop | Stop button sets an atomic flag; eval and built-in loops check it |
| Too much memory | Allocation cap (1 GB), "out of memory" error |
| No convergence in solve/integrate | Iteration limit, error that says so |
| Import missing or circular | Error naming the file; each file loads once per run |
| Direct2D device lost | Recreate the render target and redraw |
| File cannot be read or saved | Message box with the reason; editor text is kept |

No network and no built-in that writes files, so a shared `.calc` file can only compute.
No logs or health checks: it is a local desktop app and errors are shown to the user.

## Growth plan
First bottleneck: the tree-walking evaluator in `integrate`, `plot` and `ode`.
Act when: replotting `lib` functions takes more than 100 ms while panning.

## Checks that guard the design
| Rule | How it is checked |
|---|---|
| Core has no UI code | `build.bat` links the test runner from syntax, eval and math only, and fails on `windows.h` in those folders |
| No `goto`, no warnings | `build.bat` uses `-Wall -Werror`, never `-fgoto` |
| No value leaks | Test runner fails if live object count is not zero after `session_free` |
| Depth limit is safe | Test runs deep recursion to the limit and expects the error |
| COM declarations match the ABI | `static_assert` on the vtable slot of every method we call |
| Behaviour | `.calc` tests with expected output; `build.bat test` runs them all |

## Spec goal → module
| Goal | Module |
|---|---|
| 1 language | syntax, eval |
| 2 errors, stop | syntax, eval, engine |
| 3 decimal | eval |
| 4 scientific basics | math, lib |
| 5 numerical methods, plot | math, engine, ui |
| 6 complex, matrices | eval (operators), math |
| 7 library | lib, eval (`import`) |
| 8 UI | ui, engine |
| 9 C23, ownership | all, `build.bat` |
