# Temperature-dependent structural properties

`structural.property` records belong to an existing structural material. The
property key is 0 for E, 1 for initial yield stress, 2 for thermal expansion alpha,
3 for Poisson ratio. Values are SI; abscissas are absolute kelvin. Stable record
IDs are independent of physical order: evaluation explicitly sorts by kelvin.
Duplicate abscissas, nonfinite values and inconsistent range policies are errors.
Each property has at most 64 points. No allocation occurs during evaluation.

Interpolation is piecewise linear. Default range policy rejects temperatures
outside the table. Explicit clamp policy uses the nearest endpoint and emits a
material-validity warning. There is no hidden extrapolation. Missing tables use
the scalar structural/plastic material property.

Thermal strain is the exact piecewise-linear integral of alpha from the material
reference temperature to the local temperature, not alpha(T) multiplied by deltaT.
Spatial thermal fields require identical FEM mesh identity and are interpolated
with the structural shape functions at each constitutive integration point.

Current table use is explicit in nonlinear static studies. It does not silently
change the meaning of existing linear static or modal studies. Synthetic test
values are not engineering-certified material data.
