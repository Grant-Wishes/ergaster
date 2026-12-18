# Scientific visualization

The renderer remains project-owned C and Sokol, using native Metal on macOS and
the existing GL path on Linux. No scientific solver or topology is duplicated.

## CAD and camera

Four-sample MSAA, hemisphere/key/fill lighting and neutral display appearance
replace the earlier flat presentation. A cached mesh-edge pass draws feature
edges and silhouettes, selection and hover. Normals use a cofactor transform for
nonuniform scale. An adaptive near/far range maintains depth precision at CAD
millimeter scales. A small edge depth bias avoids z-fighting without drawing the
grid through the solid. The ground footprint is an approximate depth cue, not a
physically correct shadow, shadow map or ambient-occlusion solver.

Major/minor grid and local RGB axes adapt to the theme. Display appearance is
separate from physical material; Neutral, Graphite and Blue change existing
presentation color records through Command Core. No roughness/metalness system
or transparent-solid rendering is claimed.

Right drag orbits, middle drag pans, scroll zooms. F frames selection; Shift+F
frames all; O toggles perspective/orthographic. Keys 1–7 select front, back, left,
right, top, bottom, isometric. Translation gizmos have screen-relative shafts,
cone handles and hover/active state. Sketches show plane axes, dimensions,
construction/selected geometry and text/icon constraint status with DOF and
closed-profile count. There is no general filled-profile preview yet.

## Schematics and controllers

Resistor, capacitor, inductor, source, diode, switch, battery, motor and driver
symbols are drawn with vector strokes. Dots indicate terminals, ground has its
standard symbol, and selected nets use the accent color. Deterministic orthogonal
routes are a view of existing net topology. Fit layout frames devices without
modifying their definitions. Dense multi-device circuits do not yet have an
obstacle-avoiding autorouter. Live voltage/current annotations use the current
simulation state. Device-to-3D relation remains the existing entity selection.

Code uses Roboto Mono, a gutter, caret/selection, scrolling and basic lexical
color. Enter validates; Shift+Enter inserts a newline. Compile success/error is
shown contextually. The existing small language and bounded source size remain;
there is no new IDE or language server. The side panel identifies controllers,
GPIO/ADC/PWM/DAC pins and sensors.

## Simulation and plots

Run/Pause, Step, Reset and Record use one restrained control strip. Record seals
and stores the recording started with the simulation. Diagnostics show physical
time, contacts, penetration, joint error, residual and energy; electrical timing
and iterations are separate. The quality preset and playback speed remain
presentation/solver configuration controls from earlier phases.

Overlay groups cycle off, vectors, shapes+vectors and all. Legend colors match
COM/contact, velocity, force, torque and angular velocity. Velocity arrows use
0.1 m per m/s; force 0.01 m per N; torque 0.02 m per N·m and angular velocity
0.02 m per rad/s. Contact normals/joint axes scale with camera distance. Collision
bounds and limits are diagnostic geometry, not additional physical shapes.
Per-category independent toggles are not yet exposed.

Analyze shows time in seconds, channel names and units, numeric grid ticks,
selected/reference run legends, two-channel layouts and scalar comparison
statistics. Curves use bounded line segments (about 1500 samples per series),
not a rectangle at every pixel. Autoscale includes both compared runs and a
margin; a cursor readout uses the tested forward/inverse plot transform. Plot
zoom/pan and extrema-preserving decimation remain future work; recorded data and
statistics are unaffected by display sampling.

Agent shows goal/provider/budget/status, structured operation rows, experiment
outcomes and a before/candidate diff. Review, Apply and Reject use the same public
Engineering API semantics and retain the live-model review barrier. Long values
are abbreviated on screen; full structured records remain available via API.

## Structural fields

SIMULATE's contextual Structural view and ANALYZE use the existing design system.
Dedicated FEM boundary facets support mesh edges/nodes and element quality.
Result colors are sequential blue-to-yellow with explicit SI legend and optional
manual range: element-mean displacement magnitude, raw von Mises/principal stress,
raw engineering-strain norm, quality, sampled uniform-region temperature.
No stress smoothing is performed or implied. Probing reports the selected T4's
raw values; the API additionally probes nodal displacement/reaction vectors.

Deformed coordinates are presentation-only. The scale multiplier is always
labeled. Undeformed wire overlay and normalized reaction vectors are optional.
Modal shapes use an explicitly arbitrary 20 mm component peak and display Hz;
animation is independent of physical simulation time. Frozen source revision
and live revision are shown. Refinement tables/plots distinguish a displacement
criterion from stress convergence and reject mixed design/load sequences.

The element probe reports the reference centroid and linearly interpolated
displacement there (average of four T4 nodal values), alongside raw constant
stress/strain and sampled temperature. Nodal displacement/reaction values are
available through the Engineering API node probe.

The strain color scalar is the Euclidean norm of the six stored engineering
strain components, not an equivalent plastic strain or tensor invariant.
Displacement coloring is the element mean of nodal magnitudes, labeled in the
legend. Principal-stress coloring shows the largest principal value; all three
raw principal stresses remain available in result probes through the API.

## Fluid views

The existing themed canvas draws the independent CFD result grid in physical
aspect ratio. Pressure (Pa gauge), speed (m/s), temperature (K), divergence and
vorticity (1/s) maps have sequential blue/yellow color, unit legend and auto or
manual scalar limits. Grid and velocity glyphs are optional. Above 128², a labeled
2×2 display sampling bounds canvas work; probes still address every numerical
cell. Streamlines are capped quarter-cell Euler traces through cell velocity,
not a particle solver. Solid cells are visibly classified; a click reports raw
pressure/temperature and averaged face velocity. Retained snapshots show stale
status after edits, comparison temperature, and continuity versus simulation time.
Network pressure/flow/heat/pump channels join normal cross-domain Analyze plots.
No accepted fonts, icons, themes or other workspace controls were replaced.

## Numerical fidelity additions

T10 facets use four display subtriangles; solver connectivity remains independent
of this display geometry. Probed centroid displacement uses quadratic shape
functions. Raw centroid/integration-point stresses and recovered volume-weighted
nodal averages are separate. Modal amplitudes remain arbitrary.
Spatial thermal fields share the existing scientific Kelvin map. Three-dimensional
CFD displays an explicitly labeled central XY slice with projected XY arrows;
velocity magnitude includes w. No volumetric or 3D streamline claim is made.

Verify opens Numerical Quality with per-level metric, resolution, solver residual,
changes, conditional order/GCI and warnings. Confidence is an evidence category,
not a physical accuracy percentage. Failed refinement does not generate a success
badge. Dark/Light themes, font assets, icons and normal workspace navigation are
unchanged. Mechanical overlays report actual substeps and strong-coupling status.

Compute execution controls are additive: structural/spatial-heat and CFD study
panels expose CPU/CUDA/AUTO, and result/Numerical Quality views show the actual
backend and FP64 precision. Scientific maps, units, deformation scales, raw versus
recovered fields, themes, fonts and icons are unchanged. GPU fields are refreshed
to the existing host visualization representation on demand; GPU compute is not a
second renderer. Large interactive readbacks can cost more than headless runs.

## Advanced fluid maps

The existing Fluid canvas adds flow-model selection and model-specific maps:
SST k (m²/s²), omega (s⁻¹), nu_t (m²/s), wall y+ and molecular shear (Pa);
Euler density (kg/m³), Mach and total energy density (J/m³). Gas pressure legends
say absolute; incompressible pressure remains gauge. Wall statistics show
min/area-mean/max and valid area fraction. Three-dimensional views remain central
XY slices with projected arrows, not volume rendering.

Surface-transfer controls preview global force and moment, then solve and adopt
a structural result in the existing Analyze workflow. Thermal transfers retain
heat/result evidence. None of these maps imply moving-body FSI or spatial CHT.

The thermal surface-transfer inspector accepts explicit reference T, L and U
for derived wall h/Nu/Re/Pr diagnostics. Heat is positive into the fluid. An
undefined coefficient at zero temperature difference is labelled explicitly.
These controls do not change the CFD thermal boundary condition.

Automatic fluid color ranges treat variations below 64 machine epsilons relative
to the field magnitude as numerically uniform. The legend states that explicitly
and uses a uniform color bar, avoiding amplification of floating-point noise.
Raw fields/probes and explicit manual ranges retain their original values.
