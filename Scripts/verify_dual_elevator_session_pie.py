"""Run two native 2F-to-1F warehouse jobs on the default map.
Add -WarehouseSessionTest -QA12Reload to save and resume while a vehicle crosses the 2F doorway.
-QA12Run=<name> identifies the output in Saved/Testing/QA20261202.
"""
from pathlib import Path
import json, time, traceback, unreal

unreal.EditorPythonScripting.set_keep_python_script_alive(True)
root=Path(unreal.Paths.project_dir()).resolve()
out=root/'Saved/Testing/QA20261202'
out.mkdir(parents=True,exist_ok=True)
cmd=unreal.SystemLibrary.get_command_line()
restore='-QA12Reload' in cmd
assert not restore or '-WarehouseSessionTest' in cmd, 'Use the isolated session path'
label='Reload' if restore else 'Continuous'
label+=next((t.split('=',1)[1] for t in cmd.split() if t.startswith('-QA12Run=')),'')
editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
assert level.load_level('/Game/FirstPerson/Lvl_FirstPerson')
level.editor_request_begin_play()
report={'passed':False,'case':label,'events':[],'door_samples':[]}
trace=(out/(label+'.jsonl')).open('w',encoding='utf-8')
started=time.monotonic()

def allof(world, cls):
    return unreal.GameplayStatics.get_all_actors_of_class(world, cls)

def lookup(world):
    pc=unreal.GameplayStatics.get_player_controller(world,0)
    instance=unreal.GameplayStatics.get_game_instance(world)
    ss=next(s for s in unreal.ObjectIterator(unreal.WarehouseExperimentSubsystem) if s.get_outer()==instance)
    return pc,ss

def note(key, **data):
    report['events'].append(dict(event=key,**data));print('QA12',key,json.dumps(data,ensure_ascii=False))

def run():
    while not (world:=editor.get_game_world()): yield
    pc,ss=lookup(world)
    assert pc.set_simulation_speed(4)
    allof(world,unreal.WarehouseFocusDirector)[0].set_manual_operations(True,False)
    for zone in allof(world,unreal.WarehouseInboundZone): zone.set_actor_tick_enabled(False)
    while unreal.GameplayStatics.get_time_seconds(world)<1.: yield
    labels=['WH_AutonomousForklift','WH_AutonomousForklift_02']
    sources=['MZ_Pallet_L2_Left_1_0_0','MZ_Pallet_L2_Right_2_0_1']
    jobids=['QA12-'+label+'-1','QA12-'+label+'-2']
    destinations=[(-800.,-1570.,0.),(-800.,-1395.,0.)]
    def bind(world):
        mats={a.get_actor_label():a for a in allof(world,unreal.Actor)}
        return [mats[n] for n in labels],[mats[n] for n in sources],next(e for e in allof(world,unreal.WarehouseElevator))
    vehicles,pallets,lift=bind(world)
    strength=allof(world,unreal.WarehouseDamageSystem)[0]
    cargo=[list(p.get_wrapped_cargo()) for p in pallets]
    assert all(cargo), [str(p.receipt_state) for p in pallets]
    for i,v in enumerate(vehicles):
        assert v.submit_job(unreal.WarehouseWorkOrder(job_id=jobids[i],source_system='FMS-QA',pallet=pallets[i],
            destination=unreal.Transform(location=unreal.Vector(*destinations[i]),rotation=unreal.Rotator(yaw=180.)))),v.get_editor_property('last_error_message')
        if not v.powered: v.toggle_power()
    note('jobs_accepted',t=unreal.GameplayStatics.get_time_seconds(world), jobs=jobids)
    next_sample=1; next_progress=60; saved=False; resume_at=None; exit_owner=None; capture_count=0
    while True:
        now=unreal.GameplayStatics.get_time_seconds(world)
        assert now<1100, 'Simulation 1100s limit'
        if not saved and restore and lift.current_floor==1 and lift.reserved_vehicle and lift.can_exit(lift.reserved_vehicle):
            owner=lift.reserved_vehicle
            span=(owner.get_actor_location()-lift.boarding_pose(1).translation).length()
            if 95<span<140:
                exit_owner=owner.get_actor_label()
                note('save_in_doorway',t=now,owner=exit_owner,span=span)
                assert ss.save_session_and_exit(),ss.session_message
                while not (world:=editor.get_game_world()) or not (pc:=unreal.GameplayStatics.get_player_controller(world,0)) or not pc.is_main_menu(): yield
                assert ss.continue_session(),ss.session_message
                while ss.loading: yield
                world=editor.get_game_world();pc,ss=lookup(world)
                assert not pc.is_main_menu(),ss.session_message
                vehicles,pallets,lift=bind(world)
                strength=allof(world,unreal.WarehouseDamageSystem)[0]
                cargo=[list(p.get_wrapped_cargo()) for p in pallets]
                saved=True;resume_at=unreal.GameplayStatics.get_time_seconds(world)
                note('resumed',t=resume_at,owner=lift.reserved_vehicle.get_actor_label() if lift.reserved_vehicle else None)
                assert lift.reserved_vehicle and lift.reserved_vehicle.get_actor_label()==exit_owner
                last_time=None
                while capture_count<25:
                    now=unreal.GameplayStatics.get_time_seconds(world)
                    if now==last_time: yield;continue
                    last_time=now
                    gate=[c for c in lift.get_components_by_class(unreal.StaticMeshComponent) if c.get_name() in ('Gate_1_1','Gate_1_-1')]
                    opening=min(abs(lift.get_actor_transform().inverse_transform_location(c.get_world_location()).y)-60. for c in gate)
                    owner=lift.reserved_vehicle
                    permit=bool(owner and lift.can_exit(owner))
                    report['door_samples'].append(dict(t=now,opening=opening,permit=permit))
                    assert opening>=124 and permit,report['door_samples']
                    capture_count+=1
                    yield
                note('door_25_frames_passed',minimum_opening_cm=min(x['opening'] for x in report['door_samples']))
        if now>=next_sample:
            next_sample=now+1.
            rows=[]
            for v,p in zip(vehicles,pallets):
                loc=v.get_actor_location(); pp=p.get_actor_location()
                rows.append(dict(pos=[loc.x,loc.y,loc.z],yaw=v.get_actor_rotation().yaw,status=v.status,held=bool(v.get_supported_pallet()),pallet=[pp.x,pp.y,pp.z],state=str(v.ai_state)))
            trace.write(json.dumps(dict(t=now,floor=lift.current_floor,transfers=lift.completed_transfers,lift=lift.status,vehicles=rows),ensure_ascii=False)+'\n'); trace.flush()
        if now>=next_progress:
            note('progress',t=now,lift=lift.status,states=[v.status for v in vehicles]);next_progress+=60
        faults=[v.status for v,j in zip(vehicles,jobids) if j==v.active_job.job_id and v.ai_state==unreal.WarehouseAIState.FAULT]
        if faults: raise AssertionError((now,faults))
        if all(j in v.completed_job_ids for j,v in zip(jobids,vehicles)):
            errors=[]
            for i,v in enumerate(vehicles):
                p=pallets[i]; delta=p.get_actor_location()-unreal.Vector(*destinations[i]);errors.append(delta.length())
                assert delta.length()<5 and not v.get_supported_pallet(),(i,float(delta.length()),v.status)
                assert cargo[i] and all(c in strength.get_supported_actors(p,True) for c in cargo[i]),(i,'load no longer supported')
            assert not restore or (saved and capture_count==25)
            assert lift.completed_transfers>=4
            note('both_unloaded_and_withdrawn',t=now,errors_cm=errors,completed_transfers=lift.completed_transfers)
            return
        yield

steps=run()
def tick(_dt):
    try:
        assert time.monotonic()-started<2400,'Wall time limit'
        next(steps);return
    except StopIteration:
        report['passed']=True
    except Exception:
        report['error']=traceback.format_exc()
    trace.close()
    (out/(label+'.json')).write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print('QA12_RESULT',label,report['passed'],report.get('error',''))
    unreal.unregister_slate_post_tick_callback(handle)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()
handle=unreal.register_slate_post_tick_callback(tick)
