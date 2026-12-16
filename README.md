# sci-calc

A scientific calculator for Windows with a small functional language for writing
your own functions and libraries. Written in C23 for
[tcc-win](https://github.com/s81/tcc-win), with no third-party libraries.

![sci-calc in the dark theme](docs/screenshots/dark.png)

## Build

Needs x86_64 Windows 10 or later and tcc-win (built and tested with `main` at
commit `58c5034`).

```bat
build.bat          rem builds build\sci-calc.exe
build.bat test     rem builds and runs the tests
```

The compiler is taken from `C:\tcc-win\tcc.exe`, or from the `TCC` variable.
To run the app elsewhere, copy `sci-calc.exe` together with the `lib` folder
beside it. `sci-calc.exe file.calc` opens a file in the editor.

## The language

```
# Variables and functions
r = 2
area(x) = pi * x ^ 2
area(r)
fact(n) = if n <= 1 then 1 else n * fact(n - 1)
fact(10)
let a = 3 in a * a

# Lambdas and lists
map(x -> x ^ 2, range(1, 5))
filter(x -> x > 2, [1, 2, 3, 4])
fold((a, b) -> a + b, 0, range(1, 100))

# Numerical methods
solve(x -> x ^ 2 - 2, 1)
deriv(sin, 0)
integrate(x -> x ^ 2, 0, 3)
ode((t, y) -> y, 0, 1, 1)

# Exact decimals, complex numbers, matrices
0.1d + 0.2d == 0.3d
(1 + 2i) * (3 - 1i)
linsolve(matrix([[2, 1], [1, 3]]), [3, 5])

# Libraries and plots
import "stats.calc"
median([5, 1, 4])
plot(sin, -pi, pi)
```

| Group | Names |
|---|---|
| Lists | `map` `filter` `fold` `range` `len` `get` `push` |
| Maths | `sin` `cos` `tan` `asin` `acos` `atan` `atan2`, the hyperbolic functions, `exp` `ln` `log10` `log2` `sqrt` `cbrt` `hypot` `gamma` `lgamma` `floor` `ceil` `round` `abs` `mod`; `pi` `e` `tau` |
| Numerical | `solve(f, start)` `deriv(f, x)` `integrate(f, a, b)` `ode(f, t0, y0, t1)` |
| Numbers | `real` (decimal to double), `complex` `re` `im` `arg` `conj` |
| Matrices | `matrix` `identity` `transpose` `det` `inverse` `linsolve` `rows` |
| `stats.calc` | `sum` `mean` `variance` `pvariance` `stddev` `median` `smallest` `largest` `sort` `concat` |
| `combinatorics.calc` | `factorial` `choose` `permutations` |

- A statement ends at a newline or `;`. `#` starts a comment.
- `1.5` is a binary double; `1.5d` is an exact decimal. A decimal mixes only with
  whole numbers, so that nothing is rounded without you noticing.
- There are no loops and nothing is changed in place; use recursion (tail calls
  take no extra space) or `map`, `filter` and `fold`.

## The window

Editor on the left, history in the middle, plot on the right, input line below.

| Action | Keys or mouse |
|---|---|
| Evaluate the input line; earlier lines | Enter; Up and Down |
| Stop a long calculation | Esc or Stop |
| New, open, save, save as | Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S |
| Run the editor's text | F5 or Run |
| Zoom the plot | Mouse wheel, or `+` and `-` after clicking it |
| Pan the plot | Drag, or Left and Right |

## Layout

`src/syntax` parses, `src/eval` runs, `src/math` holds the built-ins,
`src/engine` runs evaluation on its own thread, `src/ui` is the Windows app and
`lib` the libraries. See [docs/design.md](docs/design.md).

## Licence

MIT, see [LICENSE](LICENSE). The exception is `third_party/tcc_decimal.h`, which
comes from tcc-win and is under the
[LGPL 2.1](third_party/LGPL-2.1.txt). Programs built by tcc-win also include
parts of its runtime library.
