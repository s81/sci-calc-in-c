# 0002: Errors are return values
Status: accepted — 2026-12-16
Context: errors can happen at any depth; there is no `goto`.
Decision: eval functions return a status and write the value or error to out-parameters.
Why not the others: `longjmp` skips releases and the ownership checker cannot follow it.
Cost: more checks at call sites.
