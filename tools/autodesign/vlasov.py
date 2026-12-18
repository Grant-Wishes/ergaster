"""Closed-form thin-walled open-section oracles (Vlasov torsion), independent of Ergaster.

Used as a reference to *explain* and validate Beam-versus-Shell differences of I and channel sections; it never corrects a
result and never enters a certification. Thin-walled idealization on the wall midlines (uniform thickness per wall):

  I section (doubly symmetric): shear centre = centroid, Cw = tf bf^3 h^2 / 24, h = H - tf
  channel (web at y in [0, tw], flanges toward +y): shear centre on the symmetry axis, outside the web,
      e = 3 b^2 tf / (h tw + 6 b tf) from the web midline, b = bf - tw/2,
      Cw = tf h^2 b^3 / 12 * (3 b tf + 2 h tw) / (6 b tf + h tw)
  Saint-Venant constant J = sum(b t^3) / 3 (open walls), warping length a = sqrt(E Cw / (G J)).

Cantilever, tip torque T, warping restrained at the root and free at the tip: theta(L) = T/(GJ) (L - a tanh(L/a)).
Cantilever torsion frequencies solve E Cw th'''' - G J th'' - rho Ip w^2 th = 0 with th(0) = th'(0) = 0 and
th''(L) = 0, G J th'(L) - E Cw th'''(L) = 0 (Ip about the shear centre).
"""
import math

import problem as P

E, NU, RHO, L = P.YOUNG, P.POISSON, P.DENSITY, P.BOOM_LENGTH_M
G = E / (2 * (1 + NU))


def section(family, design):
    """Area, centroid y (from the web outer face for the channel), Iy (vertical bending), Iz (lateral), J, Cw, shear-centre data. SI (m)."""
    bf, h_out, tw, tf = (design[key] * 1e-3 for key in ("bf", "H", "tw", "tf"))
    web = h_out - 2 * tf
    area = 2 * bf * tf + web * tw
    iy = tw * web ** 3 / 12 + 2 * (bf * tf ** 3 / 12 + bf * tf * ((h_out - tf) / 2) ** 2)
    j = (2 * bf * tf ** 3 + web * tw ** 3) / 3
    h = h_out - tf
    if family == "ibeam":
        iz = (2 * tf * bf ** 3 + web * tw ** 3) / 12
        return dict(area=area, yc=0.0, iy=iy, iz=iz, j=j, cw=tf * bf ** 3 * h * h / 24, e=0.0, d=0.0, ysc=0.0)
    yc = (web * tw * tw / 2 + 2 * bf * tf * bf / 2) / area
    iz = web * tw ** 3 / 12 + web * tw * (tw / 2 - yc) ** 2 + 2 * (tf * bf ** 3 / 12 + bf * tf * (bf / 2 - yc) ** 2)
    b = bf - tw / 2
    e = 3 * b * b * tf / (h * tw + 6 * b * tf)
    cw = tf * h * h * b ** 3 / 12 * (3 * b * tf + 2 * h * tw) / (6 * b * tf + h * tw)
    ysc = tw / 2 - e                     # shear centre coordinate (outside the web, on the side away from the flanges)
    return dict(area=area, yc=yc, iy=iy, iz=iz, j=j, cw=cw, e=e, d=yc - ysc, ysc=ysc)


def tip_twist_per_torque(s, length=L):
    a = math.sqrt(E * s["cw"] / (G * s["j"]))
    return (length - a * math.tanh(length / a)) / (G * s["j"]), a


def _torsion_det(s, rho_ip, length=L):
    def det(w):
        sq = math.sqrt((G * s["j"]) ** 2 + 4 * E * s["cw"] * rho_ip * w * w)
        a2, b2 = (G * s["j"] + sq) / (2 * E * s["cw"]), (sq - G * s["j"]) / (2 * E * s["cw"])
        a, b = math.sqrt(a2), math.sqrt(b2)
        t1 = (a * math.sinh(a * length) + b * math.sin(b * length), a * math.cosh(a * length) - a * math.cos(b * length))
        t2 = (a2 * math.cosh(a * length) + b2 * math.cos(b * length), a2 * math.sinh(a * length) + a * b * math.sin(b * length))
        t3 = (a2 * a * math.sinh(a * length) - b2 * b * math.sin(b * length), a2 * a * math.cosh(a * length) + a * b2 * math.cos(b * length))
        m = [[t2[0], t2[1]], [G * s["j"] * t1[0] - E * s["cw"] * t3[0], G * s["j"] * t1[1] - E * s["cw"] * t3[1]]]
        scale = 1 / ((abs(m[0][0]) + abs(m[0][1])) * (abs(m[1][0]) + abs(m[1][1])))
        return (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * scale
    return det


def torsion_frequencies(s, count=2, length=L):
    """Saint-Venant-only (no warping) first torsion frequency and the first Vlasov (warping) torsion roots, Hz. Uncoupled estimate."""
    rho_ip = RHO * (s["iy"] + s["iz"] + s["area"] * s["d"] ** 2)
    sv = math.sqrt(G * s["j"] / rho_ip) / (4 * length)
    det = _torsion_det(s, rho_ip, length)
    roots, previous, w = [], det(2 * math.pi * 20.0), 2 * math.pi * 20.0
    step = 2 * math.pi * 2.0
    while len(roots) < count and w < 2 * math.pi * 20000:
        nxt = w + step
        value = det(nxt)
        if previous * value < 0:
            lo, hi, flo = w, nxt, previous
            for _ in range(100):
                mid = .5 * (lo + hi)
                fm = det(mid)
                if flo * fm <= 0:
                    hi = mid
                else:
                    lo, flo = mid, fm
            roots.append(.5 * (lo + hi) / (2 * math.pi))
        w, previous = nxt, value
    return sv, roots


def bending_frequency(young_i, area, length=L):
    return 1.8751040687 ** 2 / (2 * math.pi * length ** 2) * math.sqrt(E * young_i / (RHO * area))


def open_section(family, design):
    s = section(family, design)
    per_torque, a = tip_twist_per_torque(s)
    torque = P.TIP_LOAD_N * s["e"] if family == "channel" else 0.0     # web-line vertical load about the shear centre
    theta = torque * per_torque
    sv, roots = torsion_frequencies(s)
    shear_z = P.TIP_LOAD_N * L / (G * design["tw"] * 1e-3 * design["H"] * 1e-3 * 5 / 6)
    bend_z = P.TIP_LOAD_N * L ** 3 / (3 * E * s["iy"]) + shear_z
    return {"shear_centre_from_web_mm": s["e"] * 1e3, "centroid_to_shear_centre_mm": s["d"] * 1e3, "warping_constant_mm6": s["cw"] * 1e12,
            "torsion_constant_mm4": s["j"] * 1e12, "warping_length_mm": a * 1e3, "length_over_warping_length": L / a,
            "torque_about_shear_centre_Nm": torque, "tip_twist_rad_vlasov": theta, "tip_twist_rad_saint_venant": torque * L / (G * s["j"]),
            "centroid_displacement_from_twist_mm": theta * s["d"] * 1e3, "bending_vertical_timoshenko_mm": bend_z * 1e3,
            "predicted_section_displacement_mm": (bend_z + theta * s["d"]) * 1e3,
            "frequencies_Hz": {"bending_vertical": bending_frequency(s["iy"], s["area"]), "bending_lateral": bending_frequency(s["iz"], s["area"]),
                               "torsion_saint_venant_only": sv, "torsion_vlasov_uncoupled": roots}}
