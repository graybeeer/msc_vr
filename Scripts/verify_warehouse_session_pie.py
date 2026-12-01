"""Run with -WarehouseSessionTest. Add -SessionReadTest in a fresh editor to resume the saved session."""
import json
from pathlib import Path
import time
import traceback

import unreal

unreal.EditorPythonScripting.set_keep_python_script_alive(True)
command_line = unreal.SystemLibrary.get_command_line()
assert '-WarehouseSessionTest' in command_line, 'Use the isolated session path'
read_test = '-SessionReadTest' in command_line
output = Path(unreal.Paths.project_saved_dir()) / 'Testing/WarehouseSession'
output.mkdir(parents=True, exist_ok=True)
expected_path = output / 'Expected.json'
warehouse = '/Game/FirstPerson/Lvl_FirstPerson'
menu = '/Game/Warehouse/Play/Maps/MainMenu'
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
assert level.load_level(menu if read_test else warehouse)
level.editor_request_begin_play()


def actors(world, cls):
    return unreal.GameplayStatics.get_all_actors_of_class(world, cls)


def identity(actor):
    return next((str(tag)[13:] for tag in actor.tags if str(tag).startswith('ExperimentId:')),
                'actor:' + actor.get_name())


def wait_for_player():
    while True:
        world = editor.get_game_world()
        pc = unreal.GameplayStatics.get_player_controller(world, 0) if world else None
        if pc and pc.get_controlled_pawn():
            return world, pc
        yield


def run():
    world, pc = yield from wait_for_player()
    instance = unreal.GameplayStatics.get_game_instance(world)
    session = next(s for s in unreal.ObjectIterator(unreal.WarehouseExperimentSubsystem) if s.get_outer() == instance)
    if read_test:
        assert pc.is_main_menu() and session.has_saved_session()
        assert all(not pc.open_play_mode(index) for index in (1, 2, 3))
        assert session.continue_session(), session.session_message
        while session.loading:
            yield
        world, pc = yield from wait_for_player()
        assert not pc.is_main_menu(), session.session_message
        assert not unreal.GameplayStatics.is_game_paused(world), 'The restored warehouse stayed paused'
        expected = json.loads(expected_path.read_text(encoding='utf-8'))
        vehicle = next(v for v in actors(world, unreal.WarehouseForklift) if identity(v) == expected['vehicle'])
        truck = next(t for t in actors(world, unreal.WarehouseLogisticsTruck) if identity(t) == expected['truck'])
        shipping = actors(world, unreal.WarehouseShippingSystem)[0]
        computer = actors(world, unreal.WarehouseComputer)[0]
        wait_bay = next(bay for bay in actors(world, unreal.WarehouseWaitingBay) if identity(bay) == expected['bay'])
        assert (pc.get_controlled_pawn().get_actor_location() - unreal.Vector(*expected['player'])).length() < 12
        assert abs(pc.get_control_rotation().yaw - expected['yaw']) < 1
        assert abs(vehicle.battery_percent - expected['battery']) < 1
        assert abs(vehicle.get_physical_mass_kg() - 1000) < .5
        assert len(actors(world, unreal.WarehouseCargo)) == expected['cargo_count']
        assert [identity(p) for p in truck.manifest_pallets] == expected['manifest']
        assert all(truck.is_unit_on_truck(p) for p in truck.manifest_pallets)
        assert vehicle.is_actor_tick_enabled() and truck.is_actor_tick_enabled(), 'The restored vehicle or truck never resumed ticking'
        assert any(p.name == 'QA session inbound' for p in shipping.shipping_plans)
        assert any(s.shipment_id == expected['shipment'] and s.truck == truck for s in shipping.shipments)
        assert (wait_bay.get_actor_location() - unreal.Vector(*expected['bay_position'])).length() < .2
        assert any(t.job_id == expected['job'] and t.vehicle == vehicle for t in computer.tasks)
        assert vehicle.active_job.job_id == expected['job']
        assert unreal.GameplayStatics.get_time_seconds(world) >= expected['time'] - .5
        assert actors(world, unreal.WarehouseSimulationClock)[0].requested_speed == 2
        started_at = unreal.GameplayStatics.get_time_seconds(world)
        vehicle_start = vehicle.get_actor_location()
        travelled = 0.
        while unreal.GameplayStatics.get_time_seconds(world) - started_at < 25:
            travelled = max(travelled, (vehicle.get_actor_location() - vehicle_start).length())
            if travelled > 10 and len(truck.manifest_pallets) < len(expected['manifest']):
                break
            yield
        assert travelled > 10, vehicle.status
        assert len(truck.manifest_pallets) < len(expected['manifest']), shipping.shipments[0].status
        return dict(restored=expected, continued_travel_cm=travelled,
                    remaining_truck_pallets=len(truck.manifest_pallets), message=session.session_message)

    assert not pc.is_main_menu() and all(not pc.open_play_mode(index) for index in (1, 2, 3))
    shipping = actors(world, unreal.WarehouseShippingSystem)[0]
    computer = actors(world, unreal.WarehouseComputer)[0]
    director = actors(world, unreal.WarehouseFocusDirector)[0]
    director.set_manual_operations(True, False)
    truck = next(t for t in shipping.trucks if t.initial_pallets)
    while not truck.is_manifest_ready() or not truck.manifest_pallets:
        yield
    zone = next(z for z in shipping.zones if z.inbound)
    assert shipping.schedule_shipping('QA session inbound', zone.zone_id, truck, 600, [], 1, 0, ''), shipping.last_message
    assert shipping.start_inbound(truck, zone.zone_id), shipping.last_message
    vehicle = actors(world, unreal.WarehouseForklift)[0]
    vehicle.set_editor_property('battery_percent', 76.)
    assert computer.set_vehicle_running(vehicle, True)
    computer.refresh_state()
    candidates = [item.cargo for item in computer.inventory if item.cargo and item.pallet and
                  item.pallet.receipt_state == unreal.WarehouseReceiptState.CONFIRMED]
    assert any(computer.issue_outbound(cargo, vehicle, 0) for cargo in candidates), computer.last_message
    while not vehicle.active_job.job_id:
        yield
    wait_bay = actors(world, unreal.WarehouseWaitingBay)[0]
    point = wait_bay.get_actor_location() + unreal.Vector(15, 20, 0)
    wait_bay.set_actor_location(point, False, True)
    pc.set_control_rotation(unreal.Rotator(yaw=32))
    assert pc.set_simulation_speed(2)
    position = pc.get_controlled_pawn().get_actor_location()
    expected = dict(vehicle=identity(vehicle), truck=identity(truck), job=vehicle.active_job.job_id,
                    shipment=shipping.shipments[0].shipment_id, bay=identity(wait_bay), bay_position=[point.x, point.y, point.z],
                    player=[position.x, position.y, position.z], yaw=32, battery=vehicle.battery_percent,
                    cargo_count=len(actors(world, unreal.WarehouseCargo)),
                    manifest=[identity(p) for p in truck.manifest_pallets], time=unreal.GameplayStatics.get_time_seconds(world))
    assert session.save_session_and_exit(), session.session_message
    while not pc.is_main_menu():
        yield
        _, pc = yield from wait_for_player()
    assert session.has_saved_session() and not pc.open_play_mode(1)
    expected_path.write_text(json.dumps(expected, indent=2), encoding='utf-8')
    return dict(saved=expected, message=session.session_message)


script = run()
started = time.monotonic()


def tick(_dt):
    try:
        assert time.monotonic() - started < 180, 'Session travel timed out'
        next(script)
        return
    except StopIteration as finished:
        result = dict(passed=True, **finished.value)
    except Exception:
        result = dict(passed=False, error=traceback.format_exc())
    (output / ('Reload.json' if read_test else 'Save.json')).write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    print('WAREHOUSE_SESSION_RESULT', json.dumps(result, ensure_ascii=False))
    unreal.unregister_slate_post_tick_callback(handle)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


handle = unreal.register_slate_post_tick_callback(tick)
