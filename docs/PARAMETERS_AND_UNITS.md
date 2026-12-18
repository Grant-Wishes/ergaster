# Dimensional parameters (expression model v1)

Authoritative values are finite doubles in SI. Length and angle are distinct
symbolic dimensions; scalars are dimensionless. Supported units: m, cm, mm, um,
in, ft, rad, deg. No implicit conversion from a bare nonzero number to length or
angle is permitted. Bare zero may initialize either dimension.

Grammar: sum of products; products of unary/parenthesized atoms; atoms are decimal
numbers with an optional unit, named parameters, units, or dimensionless `pi`.
Operators are + - * / and unary +/-; parentheses are supported. Addition and
subtraction require identical dimensions. Multiplication/division combine powers
of length and angle; assignment requires the declared target dimension. Division
by zero, nonfinite results, hexadecimal literals, unknown names and cycles fail.
Limits: 127-byte expressions, 63-byte identifiers, parse nesting 32, parameter
reference depth 64, dimension exponents -8..8. Decimal parsing uses C locale.

Parameters have stable IDs and a Part scope (0 means project scope). Part-local
names shadow project names. Global parameters resolve only global names. Names
must start with a letter/underscore and contain letters/digits/underscores; unit
names and pi are reserved. Definitions, not calculated values, are persisted.
Changing/deleting a parameter is a Command; invalid/cyclic dependent expressions
reject the candidate and roll back an active transaction.

Examples: `80 mm`, `plate_width / 2`, `hole_diameter * 3`, `90 deg`.
`5 mm + 3 deg` and a length assigned to a scalar are rejected.
