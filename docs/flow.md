# Flow
stage: build-slice
slice: 3
start-commit: none
updated: 2026-12-16

## Log
- 2026-12-16 started: scientific calculator with a small functional language and math library, written with tcc-win (github.com/s81/tcc-win) using its new language features, modern UI

- 2026-12-16 spec approved (docs/spec.md)

- 2026-12-16 design done (docs/design.md, decisions 0001-0005); spec goal 2 example fixed to a non-tail recursion

- 2026-12-16 plan approved (docs/plan.md)

- 2026-12-16 slice 1 done

- 2026-12-16 slice 2 done

## Later
- language has no and/or/not
- UI shows nothing while a run is in progress (the echo arrives with the result)
- tcc-win 1.1.0: fopen/fclose cannot be ownership-checked ([[owner]] on a redeclared fclose is ignored); FILE* is left unannotated
- (things seen but out of scope)
