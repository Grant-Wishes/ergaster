"""The state of a design from its global chain and its two local zones (Phase 23E vocabulary: INFEASIBLE, UNVERIFIED, GLOBAL_PASS_LOCAL_UNVERIFIED, COMPLETE_PASS)."""
import itertools
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/autodesign"))
import local_verification as LV
from local_verification import certificate

STATES = ("PASS", "FAIL", "UNVERIFIED")


def test_every_combination_has_exactly_one_documented_state():
    seen = set()
    for g, s, l in itertools.product(STATES, repeat=3):
        c = certificate(g, s, l)
        assert c["status"] in LV.DESIGN_STATES, (g, s, l, c["status"])
        seen.add(c["status"])
        # the rules, written independently of the implementation
        if "FAIL" in (g, s, l):
            expected = "INFEASIBLE"
        elif g != "PASS":
            expected = "UNVERIFIED"
        elif (s, l) == ("PASS", "PASS"):
            expected = "COMPLETE_PASS"
        else:
            expected = "GLOBAL_PASS_LOCAL_UNVERIFIED"
        assert c["status"] == expected, (g, s, l, c["status"], expected)
        assert c["complete_verified"] == (expected == "COMPLETE_PASS")
    assert seen == set(LV.DESIGN_STATES), seen            # every state of the vocabulary is produced, none outside it


def test_an_unresolved_local_zone_is_never_waived_and_never_a_failure():
    assert certificate("PASS")["status"] == "GLOBAL_PASS_LOCAL_UNVERIFIED"             # no local run at all
    assert not certificate("PASS")["complete_verified"]
    assert certificate("PASS", "PASS", "UNVERIFIED")["status"] == "GLOBAL_PASS_LOCAL_UNVERIFIED"
    assert certificate("PASS", "UNVERIFIED", "PASS")["status"] == "GLOBAL_PASS_LOCAL_UNVERIFIED"
    assert certificate("UNVERIFIED", "PASS", "PASS")["status"] == "UNVERIFIED"         # passing local zones do not repair a global gap
    assert certificate("PASS", "FAIL", "UNVERIFIED")["status"] == "INFEASIBLE"          # a local violation is established by its own evidence
    assert certificate("FAIL", "PASS", "PASS")["status"] == "INFEASIBLE"


def test_required_zones_and_invalid_input():
    assert certificate("PASS", "PASS", "UNVERIFIED", required_local=("support_zone",))["status"] == "COMPLETE_PASS"
    assert certificate("PASS", "UNVERIFIED", "PASS", required_local=("support_zone",))["status"] == "GLOBAL_PASS_LOCAL_UNVERIFIED"
    for kwargs in ({"required_local": ()}, {"required_local": ("unknown",)}, {"required_local": ("support_zone", "support_zone")}):
        try:
            certificate("PASS", "PASS", "PASS", **kwargs)
        except ValueError:
            continue
        raise AssertionError(kwargs)
    for args in (("PASS", "SINGULARITY_SUSPECTED", "PASS"), ("MAYBE", "PASS", "PASS")):
        try:
            certificate(*args)
        except ValueError:
            continue
        raise AssertionError(args)


def test_the_removed_states_and_helpers_are_gone():
    for name in ("promotion", "local_gate"):
        assert not hasattr(LV, name), name
    for old in ("GLOBAL_FAIL", "LOCAL_FAIL", "GLOBAL_UNVERIFIED_LOCAL_UNVERIFIED"):
        assert all(certificate(g, s, l)["status"] != old for g, s, l in itertools.product(STATES, repeat=3))


if __name__ == "__main__":
    for name, function in sorted(globals().items()):
        if name.startswith("test_") and callable(function):
            function()
            print("PASS", name)
    print("Design states from the global chain and the local zones: PASS")
