# 0003: One worker thread owns the session
Status: accepted — 2026-12-16
Context: evaluation must not freeze the window and must be stoppable.
Decision: a worker (`_beginthreadex`, 256 MB reserved stack) is the only code that
touches the session. Requests are queued; results are posted to the window, which
takes ownership of them. Stop is an `atomic_bool`.
Why not the others: a shared session with locks is easy to get wrong; killing a
thread leaks and corrupts.
Cost: plot zoom and pan are asynchronous.
