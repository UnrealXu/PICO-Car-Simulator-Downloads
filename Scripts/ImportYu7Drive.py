"""Import and assign existing mobile materials to the moving YU7 parts."""
from pathlib import Path

import unreal as u


assets = u.EditorAssetLibrary
folder = '/Game/CarConfigurator/VehicleComparison/YU7/Mobile'
destination = folder + '/Drive'
source = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / 'VehicleComparison/Yu7MobileSource'
original = assets.load_asset(folder + '/SM_YU7_Mobile')
materials = {str(slot.material_slot_name): slot.material_interface
             for slot in original.get_editor_property('static_materials')}
manager = u.InterchangeManager.get_interchange_manager_scripted()
editor = u.get_editor_subsystem(u.StaticMeshEditorSubsystem)

for name in ('Steering', 'FrontLeft', 'RearLeft', 'RearRight', 'FrontRight', 'Body'):
    asset_name = 'SM_Yu7Drive' + name
    target = destination + '/' + asset_name
    if assets.does_asset_exist(target):
        continue
    stage = destination + '/Import' + name
    pipeline = u.new_object(u.InterchangeGenericAssetsPipeline)
    pipeline.set_editor_property('import_offset_uniform_scale', 105.5)
    pipeline.get_editor_property('mesh_pipeline').set_editor_property('combine_static_meshes', True)
    pipeline.get_editor_property('common_meshes_properties').set_editor_property('bake_meshes', True)
    params = u.ImportAssetParameters()
    params.set_editor_property('is_automated', True)
    params.set_editor_property('override_pipelines', [u.SoftObjectPath(pipeline.get_path_name())])
    assert manager.import_asset(stage, manager.create_source_data(str(source / f'Yu7Drive{name}.glb')), params)
    meshes = [asset for path in assets.list_assets(stage, recursive=True) if isinstance(asset := assets.load_asset(path), u.StaticMesh)]
    assert len(meshes) == 1, [mesh.get_name() for mesh in meshes]
    mesh = meshes[0]
    nanite = mesh.get_editor_property('nanite_settings')
    nanite.set_editor_property('enabled', False)
    editor.set_nanite_settings(mesh, nanite, True)
    options = u.StaticMeshReductionOptions()
    options.set_editor_property('auto_compute_lod_screen_size', False)
    lods = []
    for ratio, screen in ((1., 1.), (.36, .54), (.25, .32)):
        level = u.StaticMeshReductionSettings()
        level.set_editor_property('percent_triangles', ratio)
        level.set_editor_property('screen_size', screen)
        lods.append(level)
    options.set_editor_property('reduction_settings', lods)
    assert editor.set_lods(mesh, options) == len(lods)
    mesh.set_minimum_lod_for_platform('Android', 1)
    for index, slot in enumerate(mesh.get_editor_property('static_materials')):
        material = materials[str(slot.material_slot_name)]
        assert material, slot.material_slot_name
        mesh.set_material(index, material)
    assert assets.rename_loaded_asset(mesh, target)
    assert assets.save_loaded_asset(mesh, False)
    print('YU7_DRIVE_PART', name, mesh.get_bounds(), [mesh.get_num_triangles(i) for i in range(3)])

print('YU7_DRIVE_ASSETS_READY')
