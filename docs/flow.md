# Flow
stage: done
slice: -
start-commit: none
updated: 2026-12-17

## Log
- 2026-12-16 started: scientific calculator with a small functional language and math library, written with tcc-win (github.com/s81/tcc-win) using its new language features, modern UI

- 2026-12-16 spec approved (docs/spec.md)

- 2026-12-16 design done (docs/design.md, decisions 0001-0005); spec goal 2 example fixed to a non-tail recursion

- 2026-12-16 plan approved (docs/plan.md)

- 2026-12-16 slice 1 done

- 2026-12-16 slice 2 done

- 2026-12-16 slice 3 done

- 2026-12-16 slice 4 done

- 2026-12-16 slices 5 and 6 done

- 2026-12-16 slice 7 done

- 2026-12-16 slice 8 done

- 2026-12-16 slice 9 done

- 2026-12-16 slice 10 done; all slices built

- 2026-12-16 review (fresh agent): 3 must-fix (decimal list equality crash, use-after-free when a plotted function called plot, unstoppable list comparison) and 6 should-fix items fixed, each with a test except the editor ones

- 2026-12-16 done: nothing to deploy (local tool); clean checkout builds and passes. Lessons are tests, plus one CLAUDE.md line

- 2026-12-17 second review (fresh agent, whole tree): 3 must-fix (small matrices called singular, solve returning a root that does not exist, no equality for complex or matrices in lists) and 2 cheap should-fix (complex sqrt precision, det of nan) fixed with tests; other should-fix items and some notes are under Later

- 2026-12-17 shipped: review fixes merged into main; spec now says a plot graphs one function. Lessons are tests, no new CLAUDE.md line. Later is the backlog

## Later
- goal 9 is partial: COM pointers and HANDLEs carry no [[owner]]
- import errors do not say why (missing, too large, locked)
- a failed import keeps the definitions made before the failing line
- stats: sort drops nan, median([]) gives an index error; factorial accepts non-whole numbers
- decimals print Infinity, NaN, -0 where doubles print inf, nan, 0
- Stop pressed just before a queued run starts is lost
- opening a file changes the working directory while the worker may be running
- saving overwrites an existing <name>.tmp
- a flat sum of over 1000 terms is "nested too deeply"; f(a, a) is accepted
- no automated test that libraries load from lib beside the exe
- eval/library.c holds built-ins, clashing with the spec word Library; no Save As button
- window moved to a screen with another DPI is not rescaled
- large matrix and sort built-ins cannot be stopped mid-operation
- plot zoom and pan act on x only; y follows the samples
- language has no and/or/not
- UI shows nothing while a run is in progress (the echo arrives with the result)
- tcc-win 1.1.0 ignores [[owner]] on a redeclared function (fclose); worked around by trusted wrappers in src/eval/files.c
- imports of paths with non-ASCII characters may fail (fopen uses the ANSI code page)
- integrate fails or gives 0 when the first samples miss a narrow feature
- Stop during a plot's first sampling leaves the panel on "Plotting..."
- an error in a function from the input or an earlier run selects the wrong editor line
- import refuses a file of exactly 1 MiB, which the editor can save
- choose accepts negative and non-whole numbers
- y = let p = plot(sin, 0, 1) in nope fails but still replaces the plot
- no automated tests for src/engine or the UI
- WM_SETFOCUS moves focus from the editor to the input; Esc stops only from the input
- a failed WM_CREATE probably hides the "Cannot start sci-calc." box
- a string over 4000 characters prints as only "...
- (0i)^(-0.5) gives 0 and (0i)^(-1) gives nan+nani
- design.md names session_new/register and resample(id) that the code does not have
- solve can still report a false root when a function is tiny everywhere
- the parser accepts (a b) -> a and (x) = 3
- mean([]) gives nan and smallest([]) an index error from stats.calc
- (things seen but out of scope)
