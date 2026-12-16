# 0001: Tree-walking evaluator, reference counting, tail calls
Status: accepted — 2026-12-16
Context: immutable values, closures, recursion as the only loop, long numeric loops.
Decision: evaluate the AST directly; reference-count heap values; replace the frame
on tail calls. Globals are looked up by name and `let` is not recursive, so values
cannot form cycles.
Why not the others: bytecode is more code with no measured need. A collector needs
roots from the C stack, or runs only between evaluations and lets long loops grow.
Cost: every path must release correctly (guarded by the leak check). A recursive
local function must be written at top level.
