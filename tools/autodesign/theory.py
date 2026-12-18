"""Closed-form oracles for prismatic cantilever booms (independent of Ergaster).

Euler-Bernoulli bending + a shear term (Timoshenko with web-area shear) for doubly
symmetric sections. They are *references to sanity-check the FEM*, not substitutes for it:
they cannot represent torsion/warping of open monosymmetric sections, local plate
behaviour, or clamp effects.
"""
import math

import problem as P


def _ring_props(ring):
    """Area, centroid and second moments about the origin of a simple polygon (shoelace)."""
    a = cy = cz = iyy = izz = 0.0
    n = len(ring)
    for i in range(n):
        y0, z0 = ring[i]
        y1, z1 = ring[(i + 1) % n]
        c = y0 * z1 - y1 * z0
        a += c
        cy += (y0 + y1) * c
        cz += (z0 + z1) * c
        iyy += (z0 * z0 + z0 * z1 + z1 * z1) * c      # int z^2 dA
        izz += (y0 * y0 + y0 * y1 + y1 * y1) * c      # int y^2 dA
    a *= 0.5
    return abs(a), cy / (6 * a), cz / (6 * a), abs(iyy / 12.0), abs(izz / 12.0)


def section_properties(polygons):
    """polygons: [(outer_ring, [hole_rings])] in mm. Returns A [mm^2], centroid, Iy [mm^4] (bending
    in z, about the horizontal axis) and Iz (lateral bending), taken about the centroid."""
    area = sy = sz = iy0 = iz0 = 0.0
    for outer, holes in polygons:
        for ring, sign in [(outer, 1.0)] + [(h, -1.0) for h in holes]:
            a, cy, cz, iyy, izz = _ring_props(ring)
            area += sign * a
            sy += sign * a * cy
            sz += sign * a * cz
            iy0 += sign * iyy
            iz0 += sign * izz
    cy, cz = sy / area, sz / area
    return {"A_mm2": area, "cy_mm": cy, "cz_mm": cz,
            "Iy_mm4": iy0 - area * cz * cz, "Iz_mm4": iz0 - area * cy * cy}


def shear_area_mm2(family_key, d):
    if family_key == "box":
        return 2 * d["tw"] * d["H"]
    return d["tw"] * d["H"]


def tip_deflection_m(props, shear_mm2, axis="z", length_m=P.BOOM_LENGTH_M, load_n=P.TIP_LOAD_N,
                     young=P.YOUNG, poisson=P.POISSON):
    inertia = (props["Iy_mm4"] if axis == "z" else props["Iz_mm4"]) * 1e-12
    bending = load_n * length_m ** 3 / (3 * young * inertia)
    g = young / (2 * (1 + poisson))
    shear = load_n * length_m / (g * shear_mm2 * 1e-6) if shear_mm2 else 0.0
    return bending, shear


def f1_euler_hz(props, axis="z", length_m=P.BOOM_LENGTH_M, young=P.YOUNG, rho=P.DENSITY):
    inertia = (props["Iy_mm4"] if axis == "z" else props["Iz_mm4"]) * 1e-12
    area = props["A_mm2"] * 1e-6
    return (1.8751040687 ** 2) / (2 * math.pi * length_m ** 2) * math.sqrt(young * inertia / (rho * area))


def reference(family, d):
    """Oracle numbers for a design dict (mm): mass, EB/Timoshenko deflections, EB frequencies."""
    props = section_properties(family.section(d))
    shear = shear_area_mm2(family.key, d)
    ez, sz = tip_deflection_m(props, shear, "z")
    ey, sy = tip_deflection_m(props, shear, "y")
    return {"props": props, "mass_kg": props["A_mm2"] * 1e-6 * P.BOOM_LENGTH_M * P.DENSITY,
            "disp_z_euler_m": ez, "disp_z_timoshenko_m": ez + sz,
            "disp_y_euler_m": ey, "disp_y_timoshenko_m": ey + sy,
            "f_z_euler_Hz": f1_euler_hz(props, "z"), "f_y_euler_Hz": f1_euler_hz(props, "y"),
            "sigma_nominal_z_Pa": P.TIP_LOAD_N * P.BOOM_LENGTH_M * (max(abs(p[1] - props["cz_mm"])
                                 for o, _ in family.section(d) for p in o) * 1e-3) / (props["Iy_mm4"] * 1e-12)}
