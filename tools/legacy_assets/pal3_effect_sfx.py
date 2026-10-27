"""Known PAL3 effect-group sound associations.

The retail FlexEffect database has sparse, overwritten editor slots.  These
associations cover the groups whose sound behavior can be independently
verified by the PAL3 reference implementation.
"""

from __future__ import annotations


EFFECT_GROUP_SFX_NAMES = {
    251: "wd163",
    252: "wd160",
    254: "wd163",
    255: "wd155",
    256: "wd008",
    257: "wd001",
    261: "wd163",
    264: "wd160",
    266: "wd160",
    276: "wd150",
    278: "wd150",
    297: "wd141",
    341: "wd160",
    457: "wd141",
    458: "wd140",
}


def effect_sfx_names() -> tuple[str, ...]:
    """Return the unique device SFX names in stable filename order."""
    return tuple(sorted(set(EFFECT_GROUP_SFX_NAMES.values())))
