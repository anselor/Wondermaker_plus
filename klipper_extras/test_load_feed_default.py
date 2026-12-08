"""Owner decision 2026-12-05: every head's sensor-to-nozzle length is 80 mm."""
import pytest

from wm_material import WMMaterial


class Stop(Exception):
    pass


class Config:
    def __init__(self, values):
        self.values = values

    def get_printer(self):
        return object()

    def getfloat(self, name, default, **limits):
        if name == 'load_purge_mm':
            raise Stop()
        assert name == 'load_feed_mm' and limits == {'minval': 1., 'maxval': 200.}
        return self.values.get(name, default)


@pytest.mark.parametrize('values, expected', [({}, 80.), ({'load_feed_mm': 57.}, 57.)])
def test_hand_fed_feed_defaults_to_80_and_an_explicit_value_wins(values, expected):
    material = WMMaterial.__new__(WMMaterial)
    with pytest.raises(Stop):
        WMMaterial.__init__(material, Config(values))
    assert material.load_feed_mm == expected
