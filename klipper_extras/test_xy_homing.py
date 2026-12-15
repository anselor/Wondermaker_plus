from types import SimpleNamespace as NS
import pytest
from wmp_xy_homing import XYHoming


@pytest.fixture
def rig():
    calls=[];position=[120.,90.,42.,7.];limits=[(-15,312),(-3,350),(0,305)]
    material=NS(_command_generation=1)
    sensor={'stuck':False};travels=[4.85,4.98,5.01]
    class Rail:
        def __init__(self,name,positive):self.name=name;self.positive=positive
        def get_name(self):return self.name
        def get_range(self):return (-15,312) if self.positive else (-3,350)
        def get_homing_info(self):return NS(positive_dir=self.positive,position_endstop=308. if self.positive else 0.,speed=50.,second_homing_speed=25.,retract_speed=40.)
        def get_endstops(self):return [(NS(query_endstop=lambda t:sensor['stuck']),'y')]
    kin=NS(rails=[Rail('stepper_x',True),Rail('stepper_y',False)],limits=limits)
    def move(p,speed):calls.append(('move',list(p)));position[:]=p
    def set_position(p,**kwargs):calls.append(('set',list(p)));position[:]=p
    th=NS(get_kinematics=lambda:kin,get_position=lambda:list(position),move=move,set_position=set_position,wait_moves=lambda:None,dwell=lambda t:None,get_last_move_time=lambda:0.)
    def native(cmd):
        axis=next(iter(cmd));calls.append(('home',axis));position['XYZ'.index(axis)]=308. if axis=='X' else 0.
    gcode=NS(register_command=lambda *a,**k:None,create_gcode_command=lambda c,s,p:p,quick_stop_flag=False)
    objects={'gcode':gcode,'toolhead':th,'homing':NS(cmd_G28=native),'wm_material':material}
    printer=NS(lookup_object=lambda n,default=None:objects.get(n,default),is_shutdown=lambda:False,send_event=lambda *a:calls.append(('event',a[0])))
    class State:
        def __init__(self,p):pass
        def set_axes(self,a):assert a==[1]
    class HomingMove:
        def __init__(self,p,e):self.stepper_positions=[]
        def homing_move(self,target,speed):
            calls.append(('tap',position[0],speed));travel=travels.pop(0)
            self.stepper_positions=[NS(stepper_name=n,start_pos=0,trig_pos=d,halt_pos=d,stepper=NS(get_step_dist=lambda:1.)) for n,d in [('stepper_x',-travel),('stepper_y',travel)]]
            position[:]=target
        def check_no_movement(self):return None
    cmd=NS(error=ValueError,respond_info=lambda text:calls.append(('report',text)))
    return NS(helper=XYHoming(printer),cmd=cmd,State=State,Move=HomingMove,calls=calls,position=position,limits=limits,sensor=sensor,travels=travels,material=material,objects=objects)


def execute(r):r.helper._home(r.cmd,r.State,r.Move)


def test_fixed_corner_sequence_discards_coarse_y_and_never_moves_z(rig):
    execute(rig)
    significant=[c[:2] for c in rig.calls if c[0] in ('home','tap')]
    assert significant==[('home','Y'),('home','X'),('tap',298.),('tap',298.),('tap',298.)]
    assert rig.position==[298.,0.,42.,7.]
    assert [c[1][1] for c in rig.calls if c[0]=='move'][1:]==[5.,5.,5.]
    assert all(c[1][2:]==[42.,7.] for c in rig.calls if c[0] in ('move','set'))
    assert all(c[2]==25. for c in rig.calls if c[0]=='tap')


def test_stuck_sensor_stops_before_final_approach_and_invalidates_y(rig):
    rig.sensor['stuck']=True
    with pytest.raises(ValueError,match='remained triggered'):execute(rig)
    assert not any(c[0]=='tap' for c in rig.calls)
    assert rig.limits[1]==(1.,-1.)


@pytest.mark.parametrize('travel',[0.,.1,3.9,6.1,10.])
def test_bad_contact_distance_stops_without_accepting_home(rig,travel):
    rig.travels[:]=[4.85,travel,5.]
    with pytest.raises(ValueError,match='confirmation travelled|no valid movement'):execute(rig)
    assert len([c for c in rig.calls if c[0]=='tap'])==2
    assert rig.limits[1]==(1.,-1.)


def test_disagreeing_contacts_are_not_accepted(rig):
    rig.travels[:]=[4.85,4.5,5.]
    with pytest.raises(ValueError,match='repeat contacts differ'):execute(rig)
    assert rig.limits[1]==(1.,-1.)


def test_logs_distinct_start_trigger_halt_without_changing_reference_or_motion(rig,caplog):
    reads=[]
    class Move(rig.Move):
        def homing_move(self,target,speed):
            super().homing_move(target,speed)
            for p in self.stepper_positions:
                p.start_pos=1000
                p.trig_pos=1000+p.trig_pos/.00625
                # Halt beyond trigger (ordinary overshoot) is diagnostic only:
                # it must not replace the established trigger checks.
                p.halt_pos=p.trig_pos-5 if p.stepper_name=='stepper_x' else p.trig_pos+5
                def distance(name=p.stepper_name):
                    reads.append(name)
                    return .00625
                p.stepper=NS(get_step_dist=distance)
    rig.Move=Move
    with caplog.at_level('INFO'):execute(rig)
    records=[r for r in caplog.records if str(r.msg).startswith('Fixed-X Y home ')]
    assert len(records)==3 and len(reads)==6
    for r,travel in zip(records,[4.85,4.98,5.01]):
        x,tap,observed,delta,positions,trigger_y,halt_y=r.args
        assert x==298 and observed==pytest.approx(travel)
        assert positions['stepper_x']==dict(start=1000,trigger=1000-travel/.00625,halt=1000-travel/.00625-5,step_dist_mm=.00625)
        assert positions['stepper_y']==dict(start=1000,trigger=1000+travel/.00625,halt=1000+travel/.00625+5,step_dist_mm=.00625)
        assert trigger_y==pytest.approx(-travel) and halt_y==pytest.approx(-travel-.03125)
    assert rig.position==[298.,0.,42.,7.] and rig.limits[1]==(-3,350)


def test_failed_confirmation_logs_all_positions_before_unchanged_refusal(rig,caplog):
    rig.travels[:]=[5.,7.8,5.]
    with caplog.at_level('INFO'),pytest.raises(ValueError,match='confirmation travelled 7.80000'):
        execute(rig)
    records=[r for r in caplog.records if str(r.msg).startswith('Fixed-X Y home ')]
    assert len(records)==2
    assert records[-1].args[4]['stepper_x']==dict(start=0,trigger=-7.8,halt=-7.8,step_dist_mm=1.)
    assert records[-1].args[5:]==(-7.8,-7.8)
    assert rig.limits[1]==(1.,-1.) and len([c for c in rig.calls if c[0]=='tap'])==2


def test_vendor_quick_stop_between_coarse_y_and_x_prevents_further_motion(rig):
    def native(cmd):
        rig.calls.append(('home',next(iter(cmd))))
        rig.helper.printer.quick_stop_flag=True
    rig.objects['homing'].cmd_G28=native
    with pytest.raises(ValueError,match='interrupted'):execute(rig)
    assert [c for c in rig.calls if c[0]=='home']==[('home','Y')]
    assert not any(c[0] in ('move','tap') for c in rig.calls)
def test_cancel_between_coarse_y_and_x_prevents_further_motion(rig):
    def native(cmd):
        rig.calls.append(('home',next(iter(cmd))))
        rig.material._command_generation+=1
    rig.objects['homing'].cmd_G28=native
    with pytest.raises(ValueError,match='interrupted'):execute(rig)
    assert [c for c in rig.calls if c[0]=='home']==[('home','Y')]
    assert not any(c[0] in ('move','tap') for c in rig.calls)


@pytest.mark.parametrize('after_axis',['Y','X'])
def test_bound_calibration_cancel_after_native_axis_preserves_z_and_skips_next(rig,after_axis):
    cancelled=[False];motor_off=[]
    def check(label):
        if cancelled[0]:raise ValueError('Calibration cancellation requested; stopped '+label)
    rig.objects['wmp_recovery']=NS(calibration=NS(check_cancel=check))
    rig.objects['stepper_enable']=NS(motor_off=lambda:motor_off.append(True))
    native=rig.objects['homing'].cmd_G28
    def home(cmd):
        native(cmd)
        if after_axis in cmd:cancelled[0]=True
    rig.objects['homing'].cmd_G28=home
    with pytest.raises(ValueError,match='after '+after_axis+' homing'):execute(rig)
    assert [c for c in rig.calls if c[0]=='home']==([('home','Y')] if after_axis=='Y' else [('home','Y'),('home','X')])
    assert not any(c[0] in ('move','tap') for c in rig.calls)
    assert rig.position[2:]==[42.,7.] and rig.limits[2]==(0,305)
    assert rig.limits[1]==(1.,-1.) and motor_off==[]


def test_print_owner_uses_same_xy_boundary(rig):
    def stop(phase,label,state):
        if ('home','Y') in rig.calls:raise ValueError('bound print cancelled')
    rig.material.check_stop_point=stop
    with pytest.raises(ValueError,match='bound print cancelled'):execute(rig)
    assert [c for c in rig.calls if c[0]=='home']==[('home','Y')]


def test_cancel_after_native_g28_bypasses_its_motor_off_error_handler(rig):
    # Execute the actual vendor cmd_G28 body, including its motor_off except
    # block. Cancellation must escape only after that handler has returned.
    import ast
    from pathlib import Path
    source=Path(__file__).resolve().parents[1]/'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/homing.py'
    if not source.is_file():pytest.skip('exact vendor homing source required')
    tree=ast.parse(source.read_text())
    cls=next(node for node in tree.body if isinstance(node,ast.ClassDef) and node.name=='PrinterHoming')
    method=next(node for node in cls.body if isinstance(node,ast.FunctionDef) and node.name=='cmd_G28')
    class State:
        def __init__(self,p):self.axes=[]
        def set_axes(self,axes):self.axes=axes
    namespace={'Homing':State}
    exec(compile(ast.Module(body=[method],type_ignores=[]),str(source),'exec'),namespace)
    motor_off=[];cancelled=[False]
    rig.helper.printer.command_error=ValueError
    rig.objects['stepper_enable']=NS(motor_off=lambda:motor_off.append(True))
    def check(label):
        if cancelled[0]:raise ValueError('bound cancel')
    rig.objects['wmp_recovery']=NS(calibration=NS(check_cancel=check))
    def home(state):
        rig.calls.append(('native_axes',list(state.axes)))
        cancelled[0]=True
    rig.objects['toolhead'].get_kinematics().home=home
    native_owner=NS(printer=rig.helper.printer)
    rig.objects['homing'].cmd_G28=lambda cmd:namespace['cmd_G28'](native_owner,cmd)
    with pytest.raises(ValueError,match='bound cancel'):execute(rig)
    assert [c for c in rig.calls if c[0]=='native_axes']==[('native_axes',[1])]
    assert motor_off==[] and rig.position[2:]==[42.,7.]


@pytest.mark.parametrize('change', ['owned','different_handle','different_file','different_sd','different_stats','different_session','different_material','later_generation','wrong_fence','fault','quick_stop','not_pending','not_from_sd','openace','AFC'])
def test_print_cancel_generation_fence_records_owned_axis_boundary(rig,change):
    handle=object();sd=NS(current_file=handle,is_cmd_from_sd=lambda:True)
    stats=NS(filename='cold-start.gcode');rig.objects.update(virtual_sdcard=sd,print_stats=stats)
    if change=='not_from_sd':sd.is_cmd_from_sd=lambda:False
    rig.material.session_id='session';active=[False];recorded=[]
    cancellation=NS(_coupling_finish_generation=1,_print_cancel={'phase':'stopping'})
    rig.material._cancellation=lambda:cancellation
    rig.material._print_cancel_active=lambda:active[0]
    rig.material.stop_requested=lambda:({'scope':'print','cancel_id':'stop'} if active[0] else None)
    def stop(phase,label,state):
        if active[0]:
            recorded.append((phase,label));raise ValueError('Print cancellation requested; stopped at '+label)
    rig.material.check_stop_point=stop
    native=rig.objects['homing'].cmd_G28
    def home(cmd):
        native(cmd);active[0]=True;rig.material._command_generation=2
        if change=='different_handle':sd.current_file=object()
        elif change=='different_file':stats.filename='replacement.gcode'
        elif change=='different_sd':rig.objects['virtual_sdcard']=NS(current_file=handle)
        elif change=='different_stats':rig.objects['print_stats']=NS(filename=stats.filename)
        elif change=='different_session':rig.material.session_id='new-session'
        elif change=='different_material':rig.objects['wm_material']=NS(_command_generation=2)
        elif change=='later_generation':rig.material._command_generation=3
        elif change=='wrong_fence':cancellation._coupling_finish_generation=0
        elif change=='fault':rig.helper.printer.is_shutdown=lambda:True
        elif change=='quick_stop':rig.helper.printer.quick_stop_flag=True
        elif change=='not_pending':cancellation._print_cancel['phase']='cooling'
        elif change in ('openace','AFC'):rig.objects[change]=object()
    rig.objects['homing'].cmd_G28=home
    with pytest.raises(ValueError,match='stopped at after Y homing' if change=='owned' else 'XY homing interrupted'):
        execute(rig)
    assert recorded==([('xy_homing','after Y homing')] if change=='owned' else [])
    assert [c for c in rig.calls if c[0]=='home']==[('home','Y')]
    assert rig.position[2:]==[42.,7.] and rig.limits[1]==(1.,-1.)


# Untimed contacts: the vendor MCU can report a trigger time after the steps it
# actually ran, so the trigger maps beyond the halt (2026-12-04 14:50:59).
def untimed_rig(rig):
    """A travel given as ('untimed', halt) halted at that travel but its trigger
    maps to the end of the 10 mm seek."""
    class Move(rig.Move):
        def homing_move(self,target,speed):
            entry=rig.travels[0]
            if isinstance(entry,tuple):
                rig.travels[0]=10.
                super().homing_move(target,speed)
                for p in self.stepper_positions:
                    p.halt_pos=entry[1] if p.stepper_name=='stepper_y' else -entry[1]
            else:
                super().homing_move(target,speed)
    rig.Move=Move
    return rig


def untimed_warnings(caplog):
    return [r for r in caplog.records if r.levelname=='WARNING' and 'could not be timed' in r.getMessage()]


def test_untimed_first_tap_is_repeated_and_clean_taps_verify(rig,caplog):
    untimed_rig(rig).travels[:]=[('untimed',6.8375),4.99,4.99,5.]
    with caplog.at_level('INFO'):execute(rig)
    assert len([c for c in rig.calls if c[0]=='tap'])==4
    assert len(untimed_warnings(caplog))==1
    report=[c[1] for c in rig.calls if c[0]=='report'][-1]
    assert 'first reference travel 4.99000 mm; repeat travel 4.99000 / 5.00000 mm' in report
    assert rig.limits[1]==(-3,350) and rig.position==[298.,0.,42.,7.]


@pytest.mark.parametrize('where',[1,2])
def test_untimed_confirmation_tap_is_repeated_and_not_compared(rig,caplog,where):
    taps=[4.9,5.,5.1]
    taps.insert(where,('untimed',7.))
    untimed_rig(rig).travels[:]=taps
    with caplog.at_level('INFO'):execute(rig)
    assert len([c for c in rig.calls if c[0]=='tap'])==4 and len(untimed_warnings(caplog))==1
    assert 'repeat travel 5.00000 / 5.10000 mm' in [c[1] for c in rig.calls if c[0]=='report'][-1]


def test_three_untimed_contacts_refuse_plainly(rig,caplog):
    untimed_rig(rig).travels[:]=[('untimed',6.),('untimed',6.),('untimed',6.),5.]
    with caplog.at_level('INFO'),pytest.raises(ValueError,match='^Y homing failed: the Y endstop contact could not be timed. Home again.$'):
        execute(rig)
    assert len([c for c in rig.calls if c[0]=='tap'])==3 and len(untimed_warnings(caplog))==3
    assert rig.limits[1]==(1.,-1.)
    after=rig.calls[max(i for i,c in enumerate(rig.calls) if c[0]=='tap')+1:]
    assert not any(c[0] in ('home','tap') for c in after)
    assert all(c[1][0]==298. and c[1][2:]==[42.,7.] for c in rig.calls if c[0] in ('move','set'))


def test_clean_sequence_takes_exactly_three_taps_without_warnings(rig,caplog):
    with caplog.at_level('INFO'):execute(rig)
    assert len([c for c in rig.calls if c[0]=='tap'])==3 and untimed_warnings(caplog)==[]


def test_full_seek_without_contact_keeps_the_existing_refusal(rig,caplog):
    rig.travels[:]=[10.,5.,5.]  # trigger == halt == full 10 mm: no early stop
    with caplog.at_level('INFO'),pytest.raises(ValueError,match='no valid movement'):execute(rig)
    assert untimed_warnings(caplog)==[] and rig.limits[1]==(1.,-1.)


def test_switch_still_triggered_before_a_repeat_keeps_the_existing_refusal(rig):
    untimed_rig(rig).travels[:]=[('untimed',6.),5.,5.,5.]
    original=rig.Move.homing_move
    def stuck_after(self,target,speed):
        original(self,target,speed)
        rig.sensor['stuck']=True
    rig.Move.homing_move=stuck_after
    with pytest.raises(ValueError,match='remained triggered'):execute(rig)
    assert len([c for c in rig.calls if c[0]=='tap'])==1 and rig.limits[1]==(1.,-1.)


# WM-75 (2026-12-10): a first fixed-X tap far from 5 mm means Y moved between
# the preliminary Y home and the check (steps lost during the X home).

def test_shifted_first_tap_rehomes_x_and_repeats_the_taps(rig, caplog):
    rig.travels[:] = [8.2125, 4.85, 4.98, 5.01]
    with caplog.at_level('WARNING'):
        execute(rig)
    significant = [c[:2] for c in rig.calls if c[0] in ('home', 'tap')]
    assert significant == [('home', 'Y'), ('home', 'X'), ('tap', 298.), ('home', 'X'),
                           ('tap', 298.), ('tap', 298.), ('tap', 298.)]
    assert any('Y moved 3.21 mm between the first Y home and the fixed-X check' in r.getMessage()
               for r in caplog.records)
    assert rig.position == [298., 0., 42., 7.] and rig.limits[1] == (-3, 350)


def test_a_repeated_shift_fails_with_a_clear_message(rig):
    rig.travels[:] = [8.2125, 7.9, 5., 5.]
    with pytest.raises(ValueError, match='Y homing failed: Y moved 2.90 mm again after X was homed again'):
        execute(rig)
    assert [c[:2] for c in rig.calls if c[0] == 'home'] == [('home', 'Y'), ('home', 'X'), ('home', 'X')]
    assert rig.limits[1] == (1., -1.)


@pytest.mark.parametrize('travel', [4.0, 6.0, 4.85])
def test_a_first_tap_within_a_millimetre_is_accepted(rig, travel):
    rig.travels[:] = [travel, 4.98, 5.01]
    execute(rig)
    assert [c[1] for c in rig.calls if c[0] == 'home'] == ['Y', 'X']


def x_move(over_a, over_b, name='x'):
    return NS(stepper_positions=[
        NS(stepper_name='stepper_x', endstop_name=name, start_pos=0, trig_pos=1000, halt_pos=1000 + over_a,
           stepper=NS(get_step_dist=lambda: .00625)),
        NS(stepper_name='stepper_y', endstop_name=name, start_pos=0, trig_pos=-1000, halt_pos=-1000 + over_b,
           stepper=NS(get_step_dist=lambda: .00625))])


def test_every_x_homing_move_logs_trigger_and_halt(rig, caplog):
    with caplog.at_level('INFO'):
        rig.helper.note_homing_move(x_move(40, 40))           # 0.25 mm past the trigger
    records = [r for r in caplog.records if 'X homing move' in r.getMessage()]
    assert len(records) == 1 and records[0].levelname == 'INFO'
    assert 'overshoot 0.250 mm' in records[0].getMessage()


def test_x_overshoot_above_a_millimetre_warns(rig, caplog):
    with caplog.at_level('INFO'):
        rig.helper.note_homing_move(x_move(240, 240))         # 1.5 mm
    records = [r for r in caplog.records if 'X homing move' in r.getMessage()]
    assert records[0].levelname == 'WARNING' and 'overshoot 1.500 mm' in records[0].getMessage()


def test_other_homing_moves_are_not_logged_and_errors_never_escape(rig, caplog):
    with caplog.at_level('INFO'):
        rig.helper.note_homing_move(x_move(240, 240, name='y'))
        rig.helper.note_homing_move(NS(stepper_positions=[NS(endstop_name='x')]))   # malformed
    assert not [r for r in caplog.records if 'X homing move' in r.getMessage() and r.levelname != 'ERROR']
