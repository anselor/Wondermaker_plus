"""Home filament dots: the screen feed's loaded memo follows idle state (cancel)."""
from types import SimpleNamespace
from test_status_plan_cache import cached_service
from test_wm_material import material, sequence_material, service_material
from test_wmp_screen_features import publish
from wmp_screen_features import MaterialScreen

def test_home_dots_return_to_loaded_after_a_cancelled_print(cached_service):
    m, objects, state, calls = cached_service
    screen = MaterialScreen(m)
    flags = m._filament_state()._load_filament_flags(); flags.pop('h2', None)
    state['filament_switch_sensor filament2']['filament_detected'] = True
    job = {'state': 'standby'}
    objects['print_stats'] = SimpleNamespace(get_status=lambda now: dict(job))

    before = publish(screen, 2.)['filament_loaded']['h2']['state']
    job['state'] = 'printing'
    publish(screen, 2.25)
    screen.invalidate_metadata('core')  # box_modify_t* mapping change during submission
    during = publish(screen, 2.5)['filament_loaded']['h2']['state']
    job['state'] = 'cancelled'
    after = [publish(screen, t)['filament_loaded']['h2']['state'] for t in (3., 4., 10.)]
    fresh = m._filament_state()._loaded_filament_status(11.)['h2']['state']

    assert before == 'loaded' and during == 'empty'
    assert after == ['loaded'] * 3 and fresh == 'loaded'
