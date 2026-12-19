"""Capture the PC salt flats once for the headset mirror material."""

import time
import traceback

import unreal


OUTPUT = '/Game/CarConfigurator/VRCabin/T_PicoSaltFlatsReflection'
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
assets = unreal.EditorAssetLibrary
unreal.EditorPythonScripting.set_keep_python_script_alive(True)
level.editor_request_begin_play()
deadline = time.monotonic() + 120.0
ready_after = None
captured_texture = None


def capture(world, car):
    gameplay = unreal.get_default_object(unreal.GameplayStatics)
    location = car.get_actor_location() + unreal.Vector(0, 0, 90)
    transform = unreal.Transform(location)
    probe = gameplay.call_method('FinishSpawningActor', (
        gameplay.call_method('BeginDeferredActorSpawnFromClass', (
            world, unreal.SceneCaptureCube.static_class(), transform)), transform))
    component = probe.get_capture_component_cube() if hasattr(probe, 'get_capture_component_cube') else probe.get_editor_property('capture_component_cube')
    component.set_editor_property('capture_every_frame', False)
    component.set_editor_property('capture_on_movement', False)
    component.set_editor_property('hidden_actors', [car])
    target = unreal.new_object(unreal.TextureRenderTargetCube, outer=probe)
    target.set_editor_property('size_x', 128)
    component.set_editor_property('texture_target', target)
    component.set_editor_property('capture_source', unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
    component.capture_scene()
    rendering = unreal.RenderingLibrary
    if assets.does_asset_exist(OUTPUT):
        texture = assets.load_asset(OUTPUT)
        rendering.convert_render_target_to_texture_cube_editor_only(world, target, texture)
    else:
        texture = rendering.render_target_create_static_texture_cube_editor_only(
            target, OUTPUT, unreal.TextureCompressionSettings.TC_DEFAULT,
            unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    assert texture and texture.get_path_name().startswith(OUTPUT + '.')
    return texture


def tick(_):
    global ready_after, captured_texture
    try:
        now = time.monotonic()
        assert now < deadline, 'The PC showroom did not settle in time'
        world = editor.get_game_world()
        if captured_texture is not None:
            if world:
                return
            unreal.unregister_slate_post_tick_callback(callback)
            try:
                assert assets.save_loaded_asset(captured_texture, False)
                unreal.log(f'PICO_PROBE_BAKED {captured_texture.get_path_name()}')
            finally:
                unreal.EditorPythonScripting.set_keep_python_script_alive(False)
            return
        if not world:
            return
        actors = {actor.get_class().get_name(): actor
                  for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)}
        if 'BP_AudiA5_C' not in actors or 'Ultra_Dynamic_Sky_C' not in actors:
            return
        if ready_after is None:
            actors['Ultra_Dynamic_Sky_C'].set_editor_property('Time of Day', 800.0)
            ready_after = now + 5.0
            return
        if now < ready_after:
            return
        captured_texture = capture(world, actors['BP_AudiA5_C'])
        level.editor_request_end_play()
    except Exception:
        unreal.log_error('PICO_PROBE_ERROR ' + traceback.format_exc())
        if captured_texture is None:
            unreal.unregister_slate_post_tick_callback(callback)
            level.editor_request_end_play()
            unreal.EditorPythonScripting.set_keep_python_script_alive(False)


callback = unreal.register_slate_post_tick_callback(tick)
