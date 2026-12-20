#!/usr/bin/env python3
"""
Process a tilt geometry calibration session (tiltcal_NN.csv) recorded by the RTK Everywhere firmware.

Finds, in the frame of the tilt IMU:
  - the vector from the pole tip to the antenna phase center (the club vector), from the static poses
  - the rotation from the raw IMU sensor frame to the installed frame (a check of INSTALL_ANGLE)
  - the IMU origin relative to the tip, from the twist and rock steps, and from it the
    IMU-to-antenna lever arm (LEVER_ARM in the installed frame, LEVER_ARM2 in the sensor frame)
  - how far the IMU's own tip position is from the fitted tip, by lean angle

Usage:
  python tiltcal_analyze.py tiltcal_01.csv [--plot]

Needs numpy. --plot also needs matplotlib.
"""

import argparse
import math
import sys

import numpy as np

G0 = 9.80665
WGS84_A = 6378137.0
WGS84_E2 = 6.69437999014e-3


# ---------------------------------------------------------------------------
# Reading the file
# ---------------------------------------------------------------------------

P_COLUMNS = ("ms,index,bandDeg,sector,tiltDeg,nGnss,lat,lon,alt,altStd,gravX,gravY,gravZ,heading,headingValid,"
             "nNavi,tipLat,tipLon,tipAlt,tipValid,nMems,ax,ay,az,wx,wy,wz").split(",")


def read_session(path):
    header = {}
    gnss, navi, mems, poses, events, results = [], [], [], [], [], []
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            fields = line.strip().split(",")
            kind = fields[0]
            try:
                if kind == "H" and len(fields) >= 3 and fields[1] != "columns":
                    header[fields[1]] = ",".join(fields[2:])
                elif kind == "G" and len(fields) == 10:
                    gnss.append([float(x) for x in fields[1:10]])
                elif kind == "N" and len(fields) == 10:
                    navi.append([float(x) for x in fields[1:9]] + [int(fields[9], 16)])
                elif kind == "M" and len(fields) == 9:
                    mems.append([float(x) for x in fields[1:9]])
                elif kind == "P" and len(fields) == len(P_COLUMNS) + 1:
                    poses.append(dict(zip(P_COLUMNS, [float(x) for x in fields[1:]])))
                elif kind == "E" and len(fields) >= 4:
                    events.append((float(fields[1]), fields[2], ",".join(fields[3:])))
                elif kind == "R":
                    results.append(fields[2:])
            except ValueError:
                pass  # A line cut short by a power loss
    return header, np.array(gnss), np.array(navi), np.array(mems), poses, events, results


# ---------------------------------------------------------------------------
# Geometry helpers
# ---------------------------------------------------------------------------

def to_ned(lat_deg, lon_deg, alt, ref):
    """Small-area conversion to north, east, down in meters about ref = (lat, lon, alt)."""
    lat0 = math.radians(ref[0])
    s = math.sin(lat0)
    m = WGS84_A * (1 - WGS84_E2) / (1 - WGS84_E2 * s * s) ** 1.5
    n = WGS84_A / math.sqrt(1 - WGS84_E2 * s * s)
    north = np.radians(np.asarray(lat_deg) - ref[0]) * (m + ref[2])
    east = np.radians(np.asarray(lon_deg) - ref[1]) * (n + ref[2]) * math.cos(lat0)
    down = -(np.asarray(alt) - ref[2])
    return np.stack([north, east, down], axis=-1)


def rotation_body_to_ned(roll, pitch, yaw):
    """Aerospace Z-Y-X rotation. Matches the gravity vector used by the firmware (tiltGravityVector)."""
    cr, sr = math.cos(roll), math.sin(roll)
    cp, sp = math.cos(pitch), math.sin(pitch)
    cy, sy = math.cos(yaw), math.sin(yaw)
    return np.array([
        [cy * cp, cy * sp * sr - sy * cr, cy * sp * cr + sy * sr],
        [sy * cp, sy * sp * sr + cy * cr, sy * sp * cr - cy * sr],
        [-sp, cp * sr, cp * cr],
    ])


def gravity_from_roll_pitch(roll, pitch):
    return np.stack([-np.sin(pitch), np.sin(roll) * np.cos(pitch), np.cos(roll) * np.cos(pitch)], axis=-1)


def skew(v):
    """Cross-product matrices for an (n, 3) array: skew(v) @ r == cross(v, r)."""
    v = np.atleast_2d(v)
    z = np.zeros(len(v))
    return np.stack([
        np.stack([z, -v[:, 2], v[:, 1]], axis=-1),
        np.stack([v[:, 2], z, -v[:, 0]], axis=-1),
        np.stack([-v[:, 1], v[:, 0], z], axis=-1),
    ], axis=1)


def kabsch(source, target):
    """Rotation R minimizing |R source_i - target_i|. Rows are vectors."""
    h = source.T @ target
    u, _, vt = np.linalg.svd(h)
    d = np.sign(np.linalg.det(vt.T @ u.T))
    return vt.T @ np.diag([1, 1, d]) @ u.T


def euler_zyx_deg(r):
    pitch = math.degrees(math.asin(max(-1.0, min(1.0, -r[2, 0]))))
    roll = math.degrees(math.atan2(r[2, 1], r[2, 2]))
    yaw = math.degrees(math.atan2(r[1, 0], r[0, 0]))
    return roll, pitch, yaw


def least_squares(a, b):
    x, _, rank, _ = np.linalg.lstsq(a, b, rcond=None)
    residual = b - a @ x
    dof = max(1, len(b) - a.shape[1])
    sigma2 = float(residual @ residual) / dof
    try:
        cov = sigma2 * np.linalg.inv(a.T @ a)
    except np.linalg.LinAlgError:
        cov = np.full((a.shape[1], a.shape[1]), np.nan)
    return x, residual, np.sqrt(np.diag(cov)), rank


def parse_vector(text):
    """'LEVER_ARM2=0.03391,0.00272,0.02370' -> array, or None."""
    if not text or "=" not in text:
        return None
    try:
        return np.array([float(v) for v in text.split("=")[1].split(",")])
    except ValueError:
        return None


def decode_imu_time(ts):
    """IMU timestamps are hhmmss.sss. Returns seconds of day."""
    ts = np.asarray(ts)
    hours = np.floor(ts / 10000)
    minutes = np.floor(ts / 100) % 100
    seconds = ts - hours * 10000 - minutes * 100
    return hours * 3600 + minutes * 60 + seconds


def fmt(v, scale=1000.0, digits=1):
    return ", ".join(f"{x * scale:+.{digits}f}" for x in v)


# ---------------------------------------------------------------------------
# Static poses
# ---------------------------------------------------------------------------

def fit_vertical(poses, ned):
    """down_i = tipDown - up_i . r  ->  unknowns tipDown, r (tip to antenna phase center, IMU frame)."""
    up = -np.array([[p["gravX"], p["gravY"], p["gravZ"]] for p in poses])
    a = np.hstack([np.ones((len(poses), 1)), -up])
    x, residual, sigma, rank = least_squares(a, ned[:, 2])
    return x[1:], x[0], residual, sigma[1:], rank


def fit_3d(poses, ned, heading_sign):
    """ned_i = tip + R_i r  ->  unknowns tip (3), r (3). Uses only poses with a valid heading."""
    rows, rhs = [], []
    for p, position in zip(poses, ned):
        if not p["headingValid"]:
            continue
        g = np.array([p["gravX"], p["gravY"], p["gravZ"]])
        pitch = math.asin(max(-1.0, min(1.0, -g[0])))
        roll = math.atan2(g[1], g[2])
        r = rotation_body_to_ned(roll, pitch, heading_sign * p["heading"])
        rows.append(np.hstack([np.eye(3), r]))
        rhs.append(position)
    if len(rows) < 6:
        return None
    a = np.vstack(rows)
    b = np.concatenate(rhs)
    x, residual, sigma, rank = least_squares(a, b)
    return x[3:], x[:3], residual.reshape(-1, 3), sigma[3:], rank


def static_analysis(header, poses):
    print(f"Static poses: {len(poses)}")
    if len(poses) < 6:
        print("  Too few poses for a fit")
        return None, None, None

    ref = (poses[0]["lat"], poses[0]["lon"], poses[0]["alt"])
    ned = to_ned([p["lat"] for p in poses], [p["lon"] for p in poses], [p["alt"] for p in poses], ref)

    configured = float(header.get("antennaHeight_mm", "nan")) + float(header.get("antennaPhaseCenter_mm", "nan"))
    configured /= 1000.0

    # Vertical fit: needs only roll and pitch
    r_v, tip_down, residual_v, sigma_v, rank = fit_vertical(poses, ned)
    print("\nVertical fit (roll and pitch only, as run on the unit)")
    print(f"  Tip to antenna phase center: {fmt(r_v)} mm   (1 sigma {fmt(sigma_v)} mm)")
    print(f"  Length {np.linalg.norm(r_v) * 1000:.1f} mm, configured club length {configured * 1000:.1f} mm, "
          f"difference {(np.linalg.norm(r_v) - configured) * 1000:+.1f} mm")
    print(f"  Residual {np.sqrt(np.mean(residual_v ** 2)) * 1000:.1f} mm RMS")
    if rank < 4:
        print("  Warning: the poses do not cover enough directions, the fit is not unique")

    # Full fit with heading: try both heading senses, keep the better one
    best = None
    for sign in (1, -1):
        result = fit_3d(poses, ned, sign)
        if result is None:
            continue
        rms = np.sqrt(np.mean(np.sum(result[2] ** 2, axis=1)))
        if best is None or rms < best[0]:
            best = (rms, sign, result)

    r_apc, tip, sigma_apc = r_v, np.array([np.nan, np.nan, tip_down]), sigma_v
    if best is None:
        print("\nFull fit skipped: fewer than 6 poses with a valid IMU heading")
    else:
        rms, sign, (r_3d, tip_3d, residual_3d, sigma_3d, _) = best
        horizontal = np.sqrt(np.mean(np.sum(residual_3d[:, :2] ** 2, axis=1)))
        print(f"\nFull fit (roll, pitch and heading{'' if sign > 0 else ', heading sense reversed'})")
        print(f"  Tip to antenna phase center: {fmt(r_3d)} mm   (1 sigma {fmt(sigma_3d)} mm)")
        print(f"  Length {np.linalg.norm(r_3d) * 1000:.1f} mm, difference from configured "
              f"{(np.linalg.norm(r_3d) - configured) * 1000:+.1f} mm")
        print(f"  Residual {rms * 1000:.1f} mm RMS (horizontal {horizontal * 1000:.1f} mm)")
        print(f"  Vertical and full fits differ by {fmt(r_3d - r_v)} mm")
        r_apc, tip, sigma_apc = r_3d, tip_3d, sigma_3d

    club = -r_apc
    print(f"\n  Measured:   CLUB_VECTOR={club[0]:.4f},{club[1]:.4f},{club[2]:.4f}")
    print(f"  Configured: CLUB_VECTOR=0,0,{configured:.4f}")

    imu_tip_bias(header, poses, ref, tip)
    return r_apc, sigma_apc, ned


def imu_tip_bias(header, poses, ref, tip):
    """Compare the IMU's tip position with the fitted tip, by lean angle."""
    valid = [p for p in poses if p["tipValid"] and p["nNavi"] > 0]
    if not valid:
        print("\nIMU tip position: not compensating during any pose (turn on tilt compensation)")
        return

    lat = np.array([p["tipLat"] for p in valid])
    lon = np.array([p["tipLon"] for p in valid])
    gnss_lat = np.array([p["lat"] for p in valid])
    # The NAVI frame may give latitude and longitude in radians
    if np.median(np.abs(lat - gnss_lat)) > 0.5 and np.median(np.abs(np.degrees(lat) - gnss_lat)) < 0.5:
        lat, lon = np.degrees(lat), np.degrees(lon)
    ned = to_ned(lat, lon, [p["tipAlt"] for p in valid], ref)
    error = ned - tip

    print("\nIMU tip position minus fitted tip, by lean angle (up is positive)")
    print("  Angle  Poses  Up mean  Up vs plumb  Up 95%  Horizontal 95%   (mm)")
    plumb = [-e[2] for e, p in zip(error, valid) if p["bandDeg"] == 0]
    plumb_mean = np.mean(plumb) if plumb else float("nan")
    for band in sorted(set(p["bandDeg"] for p in valid)):
        rows = np.array([e for e, p in zip(error, valid) if p["bandDeg"] == band])
        up = -rows[:, 2]
        horizontal = np.hypot(rows[:, 0], rows[:, 1])
        h95 = np.percentile(horizontal, 95) * 1000 if not np.isnan(horizontal).all() else float("nan")
        print(f"  {band:4.0f}   {len(rows):4d}   {up.mean() * 1000:+6.1f}   {(up.mean() - plumb_mean) * 1000:+8.1f}"
              f"    {np.percentile(np.abs(up), 95) * 1000:6.1f}  {h95:8.1f}")
    print("  'Up vs plumb' does not depend on the fitted tip height: it is the clearest sign of reading high.")


def install_rotation(header, poses):
    """Rotation from the raw MEMS frame to the installed (NAVI) frame, from the averaged accelerometer."""
    usable = [p for p in poses if p["nMems"] > 0]
    if len(usable) < 3:
        print("\nInstall rotation: too few poses with raw IMU data")
        return None, 1
    accel = np.array([[p["ax"], p["ay"], p["az"]] for p in usable])
    accel_unit = accel / np.linalg.norm(accel, axis=1, keepdims=True)
    up = -np.array([[p["gravX"], p["gravY"], p["gravZ"]] for p in usable])

    best = None
    for sign in (1, -1):
        q = kabsch(sign * accel_unit, up)
        angles = np.degrees(np.arccos(np.clip(np.sum((sign * accel_unit @ q.T) * up, axis=1), -1, 1)))
        rms = np.sqrt(np.mean(angles ** 2))
        if best is None or rms < best[0]:
            best = (rms, sign, q)
    rms, sign, q = best
    roll, pitch, yaw = euler_zyx_deg(q)
    print("\nRaw IMU frame to installed frame (from the accelerometer at rest)")
    print("  " + "\n  ".join(" ".join(f"{v:+.4f}" for v in row) for row in q))
    print(f"  As Z-Y-X angles: roll {roll:+.2f}, pitch {pitch:+.2f}, yaw {yaw:+.2f} deg; fit {rms:.3f} deg RMS")
    print(f"  Configured: {header.get('installAngle', '(none)') or '(none)'}")
    print(f"  Mean accelerometer magnitude {np.mean(np.linalg.norm(accel, axis=1)):.4f} g")
    return q, sign


# ---------------------------------------------------------------------------
# Dynamic steps: IMU origin relative to the tip
# ---------------------------------------------------------------------------

def step_window(events, name):
    start = [e[0] for e in events if e[1] == name and e[2].startswith("start")]
    if not start:
        return None
    later = [e[0] for e in events if e[0] > start[0] and e[1] != name]
    return start[0], (min(later) if later else float("inf"))


def imu_origin(header, navi, mems, events, q, sign):
    """Fit a_kin = alpha x r + w x (w x r) + bias, with r from the tip to the IMU origin (installed frame)."""
    windows = [w for w in (step_window(events, "twist"), step_window(events, "rock")) if w]
    if not windows or len(mems) == 0 or len(navi) == 0:
        print("\nLever arm: no twist or rock data")
        return None

    print("\nIMU origin from the twist and rock steps")
    blocks_a, blocks_b, used = [], [], 0
    navi_t = decode_imu_time(navi[:, 1])
    order = np.argsort(navi_t)
    navi_t = navi_t[order]
    navi_roll = navi[order, 5]
    navi_pitch = navi[order, 6]

    for start, end in windows:
        rows = mems[(mems[:, 0] >= start) & (mems[:, 0] < end)]
        if len(rows) < 200:
            continue
        t = decode_imu_time(rows[:, 1])
        dt = np.diff(t)
        if np.any(dt <= 0) or np.median(dt) > 0.05:
            # IMU timestamps unusable: fall back to the frame count at the measured rate
            t = np.arange(len(rows)) * 0.01
            print("  Note: IMU timestamps not increasing, assuming 100Hz")
        accel = sign * rows[:, 2:5] @ q.T * G0
        omega = rows[:, 5:8] @ q.T

        # Angular acceleration by central difference. Smoothing the gyro would shrink the w x (w x r) term and
        # bias r along the pole; the least-squares fit averages out the extra noise instead.
        omega_s = omega
        alpha = np.gradient(omega, t, axis=0)

        gravity = gravity_from_roll_pitch(np.interp(t, navi_t, navi_roll), np.interp(t, navi_t, navi_pitch))
        a_kin = accel + G0 * gravity

        keep = slice(1, -1)  # One-sided differences at the ends
        a_mat = np.einsum("nij,njk->nik", skew(omega_s), skew(omega_s)) + skew(alpha)
        a_mat = np.concatenate([a_mat, np.broadcast_to(np.eye(3), a_mat.shape)], axis=2)
        blocks_a.append(a_mat[keep].reshape(-1, 6))
        blocks_b.append(a_kin[keep].reshape(-1))
        used += len(rows)

    if not blocks_a:
        print("  Too little data")
        return None

    x, residual, sigma, rank = least_squares(np.vstack(blocks_a), np.concatenate(blocks_b))
    r_imu, bias = x[:3], x[3:]
    print(f"  Samples used: {used}")
    print(f"  Tip to IMU origin: {fmt(r_imu)} mm   (1 sigma {fmt(sigma[:3])} mm)")
    print(f"  Accelerometer bias: {fmt(bias / G0, 1000, 2)} mg; residual {np.sqrt(np.mean(residual ** 2)):.3f} m/s^2 RMS")
    return r_imu, sigma[:3]


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("file", help="tiltcal_NN.csv pulled from the unit")
    parser.add_argument("--plot", action="store_true", help="plot the fit residuals")
    args = parser.parse_args()

    header, gnss, navi, mems, poses, events, results = read_session(args.file)
    print(f"File: {args.file}")
    for key in ("firmware", "productVariant", "imuFirmware", "installAngle", "leverArm", "clubVector",
                "antennaHeight_mm", "antennaPhaseCenter_mm", "gnssRate_s"):
        print(f"  {key}: {header.get(key, '')}")
    print(f"  Rows: {len(gnss)} GNSS, {len(navi)} NAVI, {len(mems)} MEMS, {len(poses)} poses")
    for e in events:
        if "session" in e[2] or "skipped" in e[2]:
            print(f"  {e[2]}")
    print()

    r_apc, sigma_apc, ned = static_analysis(header, poses)
    q, sign = install_rotation(header, poses)

    if r_apc is not None and q is not None:
        origin = imu_origin(header, navi, mems, events, q, sign)
        if origin is not None:
            r_imu, sigma = origin
            lever = r_apc - r_imu
            lever2 = q.T @ lever
            print("\nLever arm, IMU origin to antenna phase center")
            print(f"  Measured:   LEVER_ARM={lever[0]:.4f},{lever[1]:.4f},{lever[2]:.4f}   (installed frame)")
            print(f"              LEVER_ARM2={lever2[0]:.4f},{lever2[1]:.4f},{lever2[2]:.4f}   (sensor frame)")
            print(f"  1 sigma about {fmt(np.hypot(sigma, sigma_apc))} mm (static fit and IMU origin fit together)")
            print("  GNSS errors are correlated over minutes, so repeat the session to see the real spread.")
            configured = header.get("leverArm", "")
            vector = parse_vector(configured)
            if vector is not None:
                print(f"  Configured: {configured}")
                if configured.startswith("LEVER_ARM2"):
                    print(f"  Difference, measured - configured (sensor frame): {fmt(lever2 - vector)} mm")
                else:
                    print(f"  Difference, measured - configured: {fmt(lever - vector)} mm")

    if results:
        print("\nOn-unit results")
        for r in results:
            print("  " + ", ".join(r))

    if args.plot and ned is not None:
        import matplotlib.pyplot as plt
        tilt = [p["tiltDeg"] for p in poses]
        up = -np.array([[p["gravX"], p["gravY"], p["gravZ"]] for p in poses])
        r_v, tip_down, residual, _, _ = fit_vertical(poses, ned)
        plt.scatter(tilt, residual * 1000)
        plt.xlabel("Pole angle (deg)")
        plt.ylabel("Vertical fit residual (mm)")
        plt.grid(True)
        plt.show()


if __name__ == "__main__":
    sys.exit(main())
