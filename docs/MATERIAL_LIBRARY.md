# Material library

Phase 25B adds a built-in library of common engineering materials and fluids to the engine
(`include/lab/material_library.h`, `src/core/material_library.c`). An entry is not a new kind of record. Applying it
creates ordinary records in one transaction, which can be edited, undone and saved like any other:
- the material (density, colour);
- the structural material (E, Poisson, alpha);
- J2 data for the ductile metals;
- the EN 1993-1-2 temperature tables where they apply;
- the thermal material (conductivity, specific heat, validity range);
- a fluid medium, for fluids.

No value certifies a design: the person chooses the material, the grade and the product form.

## API

- `material.library.list {offset, limit, class}`: key, name, class (`metal`, `polymer`, `mineral`, `fluid`), basis, standard.
- `material.library.describe {key}`: every value in SI, with the standard, the source, the notes, the validity range and the temperature factors.
- `material.library.apply {key}` (EDIT, in a draft): creates the records and returns their IDs.

The record provenance is `Library 1 <key>: <standard>, <basis> values`; `describe` gives the full source.

## Basis of the values

- **minimum**: the strengths are the minimum the standard specifies for the named product form and thickness range (yield or 0.2 % proof
  strength, tensile strength, elongation). E, Poisson, alpha, conductivity and specific heat are the design or typical values named in the source.
  Concrete and glass give characteristic or mean values, as stated in their notes.
- **typical**: handbook or reference-equation values (fluids at 20 C, 101.325 kPa; concrete mean values).
- **indicative**: polymer resin or powder datasheets. A printed part is weaker, less ductile and anisotropic, and weakest across the layers.
  Values a datasheet does not give are typical and named in the notes.

## What an application creates

- **Elastic and thermal data for every solid.** The thermal validity range is the range in which the constant room-temperature values are
  offered: -20 to 100 C for metals and minerals, and up to below the heat deflection temperature for polymers. A thermal solve outside it raises
  the existing material-validity warning.
- **J2 plasticity (`structural.plastic`) only for metals with a specified minimum yield or proof strength.**
  - Linear isotropic hardening E/100: the linear strain-hardening model of EN 1993-1-5 C.6.
  - A calibrated range of 5 % equivalent plastic strain, the limit of EN 1993-1-5 C.8, never beyond the minimum elongation.
  - No heat coupling (heat fraction 0).
  - Copper R220 and brass R300 have no minimum proof strength in EN 1652, cast iron EN-GJL-250 is brittle, and polymers, concrete and glass are
    not J2 materials: they get no plastic record.
- **Temperature tables (`structural.property`) for S235JR and S355JR.** E and yield come from the reduction factors k_E,theta and k_y,theta of
  EN 1993-1-2 Table 3.1, 20 to 1100 C (1200 C, where both are zero, is left out). They are used by nonlinear static studies; outside the table the
  solve is refused.

## Entries

Solids (strengths in MPa, alpha in 1e-6/K, conductivity in W/(m K), specific heat in J/(kg K)):

| key | material | standard | basis | density kg/m3 | E, Poisson | alpha | yield | tensile | k | cp |
|---|---|---|---|---:|---|---:|---:|---:|---:|---:|
| `S235JR` | Structural steel S235JR, t <= 16 mm | EN 10025-2 | minimum | 7850 | 210 GPa, 0.3 | 12 | 235 | 360-510 | 53.3 | 440 |
| `S355JR` | Structural steel S355JR, t <= 16 mm | EN 10025-2 | minimum | 7850 | 210 GPa, 0.3 | 12 | 355 | 470-630 | 53.3 | 440 |
| `42CrMo4+QT` | Alloy steel 42CrMo4, quenched and tempered, d <= 16 mm | EN ISO 683-2 | minimum | 7850 | 210 GPa, 0.3 | 12.1 | 900 | 1100-1300 | 45.1 | 461 |
| `1.4301` | Austenitic stainless 1.4301 (X5CrNi18-10, 304), hot-rolled plate | EN 10088-2 | minimum | 7900 | 200 GPa, 0.3 | 16 | 210 | 520-720 | 15 | 500 |
| `1.4404` | Austenitic stainless 1.4404 (X2CrNiMo17-12-2, 316L), hot-rolled plate | EN 10088-2 | minimum | 8000 | 200 GPa, 0.3 | 16 | 220 | 520-670 | 15 | 500 |
| `EN-AW-6061-T6` | Aluminium EN AW-6061-T6 sheet, 3-6 mm | EN 485-2 | minimum | 2700 | 70 GPa, 0.3 | 23 | 240 | 290 | 167 | 896 |
| `EN-AW-6082-T6` | Aluminium EN AW-6082-T6 sheet, 3-6 mm | EN 485-2 | minimum | 2700 | 70 GPa, 0.3 | 23 | 260 | 310 | 172 | 897 |
| `EN-AW-7075-T6` | Aluminium EN AW-7075-T6 sheet, 1.5-3 mm | EN 485-2 | minimum | 2810 | 71.7 GPa, 0.33 | 23.6 | 470 | 540 | 130 | 960 |
| `EN-AW-5083-O` | Aluminium EN AW-5083-O/H111 sheet, 3-6.3 mm | EN 485-2 | minimum | 2660 | 70 GPa, 0.3 | 23 | 125 | 275-350 | 117 | 900 |
| `Ti-6Al-4V` | Titanium Ti-6Al-4V (Grade 5), annealed plate | ASTM B265 | minimum | 4430 | 113.8 GPa, 0.342 | 8.6 | 828 | 895 | 6.7 | 526 |
| `Ti-Grade-2` | Titanium CP Grade 2, annealed | ASTM B265 | minimum | 4510 | 105 GPa, 0.37 | 8.6 | 275 | 345 | 16.4 | 523 |
| `Cu-ETP-R220` | Copper Cu-ETP (CW004A), annealed R220, 0.2-5 mm | EN 1652 | minimum | 8930 | 110 GPa, 0.34 | 16.8 | - | 220-260 | 394 | 386 |
| `CuZn37-R300` | Brass CuZn37 (CW508L), R300, 0.2-5 mm | EN 1652 | minimum | 8440 | 110 GPa, 0.34 | 20.2 | - | 300-370 | 120 | 377 |
| `EN-GJS-400-15` | Ductile cast iron EN-GJS-400-15 | EN 1563 | minimum | 7100 | 169 GPa, 0.275 | 12.5 | 250 | 400 | 36.2 | 515 |
| `EN-GJL-250` | Grey cast iron EN-GJL-250 | EN 1561 | minimum | 7200 | 110 GPa, 0.26 | 11.7 | - | 250-350 | 48.5 | 460 |
| `PLA` | PLA (polylactide), NatureWorks Ingeo 4043D | datasheet | indicative | 1240 | 3.6 GPa, 0.36 | 68 | - | 60 | 0.11 | 1590 |
| `PETG` | PETG, Eastman Eastar 6763 | datasheet | indicative | 1270 | 2.1 GPa, 0.38 | 51 | - | 50 | 0.21 | 1300 |
| `ABS` | ABS, INEOS Terluran GP-35 | datasheet | indicative | 1040 | 2.3 GPa, 0.35 | 90 | - | 44 | 0.17 | 1400 |
| `PA12-SLS` | PA12 (polyamide 12), laser-sintered, EOS PA 2200 | datasheet | indicative | 930 | 1.65 GPa, 0.39 | 120 | - | 48 | 0.23 | 1200 |
| `PC` | Polycarbonate, Covestro Makrolon 2405 | datasheet | indicative | 1200 | 2.4 GPa, 0.37 | 65 | - | 65 | 0.2 | 1200 |
| `C30/37` | Concrete C30/37 | EN 1992-1-1 | typical | 2450 | 33 GPa, 0.2 | 10 | - | 2.9 | 1.33 | 900 |
| `glass-soda-lime` | Soda-lime-silica glass, annealed | EN 572-1 | minimum | 2500 | 70 GPa, 0.2 | 9 | - | 45 | 1 | 720 |

Fluids at 20 C and 101.325 kPa (constant properties at the reference temperature):

| key | fluid | source | density kg/m3 | viscosity Pa s | k | cp |
|---|---|---|---:|---:|---:|---:|
| `water-20C` | Water, liquid, 20 C | IAPWS-95 | 998.21 | 0.001002 | 0.598 | 4184.1 |
| `air-20C` | Dry air, 20 C, 101.325 kPa | NIST | 1.2043 | 1.821e-05 | 0.02587 | 1006.4 |
| `seawater-20C` | Seawater, salinity 35 g/kg, 20 C | Sharqawy 2010 | 1024.9 | 0.001077 | 0.602 | 3999 |
| `glycol-50-20C` | Ethylene glycol and water, 50 % by volume, 20 C | MEGlobal | 1068 | 0.0041 | 0.409 | 3420 |

## Sources

The values were checked on 29 November 2026 against reproductions of the standards and against manufacturer datasheets. The standards
themselves are paywalled; recheck the edition in force (EN 10088-2 was revised in 2024, and an EN 485-2 revision is in draft).
- **Steels:**
  - EN 10025-2 (Salzgitter), EN 1993-1-1 3.2.6 (steelconstruction.info), EN 1993-1-2 3.2-3.4 and Table 3.1 (the BS EN text; Dlubal);
  - EN ISO 683-2 (thyssenkrupp, Lucefin);
  - EN 10088-1/-2 and EN 1993-1-4 (SCI / Euro Inox Design Manual for Structural Stainless Steel, 4th edition; thyssenkrupp).
- **Aluminium:** EN 485-2 tables (Bikar), EN 1999-1-1 3.2.5, ASM typical values, Hydro EN AW-6082.
- **Titanium:** ASTM B265 (Flightmetals), ASM (Aerospace Metals).
- **Copper alloys:** Deutsches Kupferinstitut datasheets, Aurubis, Wieland.
- **Cast irons:** EN 1563 and EN 1561 tables and informative annexes (secondary reproductions; see each note).
- **Concrete:** EN 1992-1-1 Table 3.1 and 3.1.3, EN 1991-1-1 Table A.1, EN 1992-1-2 3.3.
- **Glass:** EN 572-1 via the AGC Planibel datasheet (11/2024).
- **Polymers:** NatureWorks Ingeo 4043D, Eastman Eastar 6763, INEOS Terluran GP-35, EOS PA 2200, Covestro Makrolon 2405.
- **Fluids:**
  - water: NIST Chemistry WebBook (IAPWS-95);
  - air: Lemmon et al. 2000 and Lemmon and Jacobsen 2004;
  - seawater: Sharqawy, Lienhard and Zubair 2010;
  - ethylene glycol and water: the MEGlobal guide.

## Validation

`tests/test_material_library.c` (`make test-material-library`) checks:
- the physical consistency of every entry, and that its records can hold it (the provenance is never truncated, the tables are ordered and positive);
- that every entry applies to a fresh project that validates;
- that undo removes an application, and that an application joins an open transaction.

`tests/test_material_library_agent.py`, a `validate.py` workflow, runs the three tools through API v2 in a draft.
