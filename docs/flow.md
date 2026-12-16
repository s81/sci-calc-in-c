# Flow
stage: review-change
slice: -
start-commit: none
updated: 2026-12-16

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

## Later
- window moved to a screen with another DPI is not rescaled
- large matrix and sort built-ins cannot be stopped mid-operation
- plot zoom and pan act on x only; y follows the samples
- language has no and/or/not
- UI shows nothing while a run is in progress (the echo arrives with the result)
- tcc-win 1.1.0 ignores [[owner]] on a redeclared function (fclose); worked around by trusted wrappers in src/eval/files.c
- imports of paths with non-ASCII characters may fail (fopen uses the ANSI code page)
- (things seen but out of scope)
