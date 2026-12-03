# SPDX-License-Identifier: GPL-3.0-or-later
"""Measurement validation for the assisted bed-leveling wizard."""
from math import isfinite


def completed_sweep(screws, probe_points, contacts, reduced, *, xy_tolerance=0.):
    """Bind complete results to the configured screw order and point identity.

    contacts contains all contacts per point, including discarded retries.
    reduced is supplied only by the current sweep's completion callback.
    """
    points = [tuple(point) for point, _ in screws]
    if len(points) != 4 or len(set(points)) != 4:
        raise ValueError("Four distinct screw positions are required")
    if [tuple(point) for point in probe_points] != points:
        raise ValueError("Configured probe points differ from screw positions")
    if reduced is None:
        return []
    if len(contacts) != len(screws) or len(reduced) != len(screws):
        raise ValueError("The sweep did not measure every configured screw")

    if not isfinite(xy_tolerance) or xy_tolerance < 0:
        raise ValueError("Invalid contact coordinate tolerance")

    def matches(sample, point):
        return len(sample) >= 3 and all(abs(value - wanted) <= xy_tolerance
                                       for value, wanted in zip(sample[:2], point))

    if not matches(reduced[0], points[0]):
        raise ValueError("The reference measurement does not match its screw position")
    results = []
    reference = reduced[0][2]
    for (point, name), samples, result in zip(screws, contacts, reduced):
        if not samples or not matches(result, point) or any(
                not matches(sample, point) for sample in samples):
            raise ValueError("A measurement does not match its screw position")
        heights = [sample[2] for sample in samples]
        if not all(isfinite(z) for z in (*heights, result[2], reference)):
            raise ValueError("Invalid bed measurement")
        results.append(dict(name=name, height=result[2] - reference,
                            repeatability=max(heights) - min(heights)))
    return results


def failed_corner(screws, last_contact, *, xy_tolerance=0.):
    """Name a failed corner only when the current contact uniquely identifies it."""
    if (last_contact is None or len(last_contact) < 3
            or not all(isfinite(value) for value in last_contact[:3])
            or not isfinite(xy_tolerance) or xy_tolerance < 0):
        return None
    matches = [name for point, name in screws
               if len(point) == 2 and all(abs(actual - expected) <= xy_tolerance
                   for actual, expected in zip(last_contact[:2], point))]
    return matches[0] if len(matches) == 1 else None
