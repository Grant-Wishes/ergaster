# Numerical confidence

Confidence is an evidence classification, never a probability of correctness.
The raw contributing records and warning flags remain available.

| Status | Evidence |
|---|---|
| UNVERIFIED | Fewer than three refinement levels |
| POOR | Any recorded solve fails its residual criterion, or measured balance fails |
| FAIR | Refinement not sufficiently small, oscillatory/diverging trend, or unresolved model warnings |
| GOOD | Two successive changes meet tolerance; monotonic/stationary trend; solvers and measured balances pass; no model warning |
| STRONG | GOOD plus consistent observed orders on at least four levels, valid extrapolation, and measured passing balances |

GOOD may have an unmeasured balance; this remains a warning and prevents STRONG.
Stationary results cannot establish an observed order. A stress singularity warning
is not removed because a displacement metric converges. This classification concerns
the requested metric and study configuration, not the entire model or all fields.
