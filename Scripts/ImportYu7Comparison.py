"""Run in Unreal Editor to import the local YU7 comparison asset and build its mobile LOD."""
from pathlib import Path
import os

import unreal as u


assets = u.EditorAssetLibrary
folder = '/Game/CarConfigurator/VehicleComparison/YU7'
destination = folder + '/SM_YU7'
project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
source_file = Path(os.environ.get('CARPROJECT_YU7_GLB', project.parent / '3d-car-viewing/public/models/market/2025_xiaomi_yu7.glb'))

if not assets.does_asset_exist(destination):
    assert source_file.is_file(), source_file
    manager = u.InterchangeManager.get_interchange_manager_scripted()
    pipeline = u.new_object(u.InterchangeGenericAssetsPipeline)
    pipeline.set_editor_property('import_offset_uniform_scale', 105.5)
    pipeline.get_editor_property('mesh_pipeline').set_editor_property('combine_static_meshes', True)
    common = pipeline.get_editor_property('common_meshes_properties')
    common.set_editor_property('bake_meshes', True)
    params = u.ImportAssetParameters()
    params.set_editor_property('is_automated', True)
    params.set_editor_property('override_pipelines', [u.SoftObjectPath(pipeline.get_path_name())])
    assert manager.import_asset(folder, manager.create_source_data(str(source_file)), params)
    meshes = [asset for p in assets.list_assets(folder, recursive=True)
              if isinstance(asset := assets.load_asset(p), u.StaticMesh)]
    assert len(meshes) == 1, [mesh.get_name() for mesh in meshes]
    assert assets.rename_loaded_asset(meshes[0], destination)

mesh = assets.load_asset(destination)
editor = u.get_editor_subsystem(u.StaticMeshEditorSubsystem)
nanite = mesh.get_editor_property('nanite_settings')
was_nanite = nanite.get_editor_property('enabled')
if was_nanite:
    nanite.set_editor_property('enabled', False)
    editor.set_nanite_settings(mesh, nanite, True)
options = u.StaticMeshReductionOptions()
options.set_editor_property('auto_compute_lod_screen_size', False)
settings = []
for ratio, screen in ((1.0, 1.0), (0.42, 0.25)):
    level = u.StaticMeshReductionSettings()
    level.set_editor_property('percent_triangles', ratio)
    level.set_editor_property('screen_size', screen)
    settings.append(level)
options.set_editor_property('reduction_settings', settings)
if was_nanite or mesh.get_num_lods() == 1:
    assert editor.set_lods(mesh, options) == 2
mesh.set_minimum_lod_for_platform('Android', 1)
assert assets.save_directory(folder, only_if_is_dirty=True, recursive=True)
print('YU7_IMPORT_READY', mesh.get_path_name(), mesh.get_bounds(),
      [mesh.get_num_triangles(index) for index in range(mesh.get_num_lods())],
      [str(slot.material_slot_name) for slot in mesh.get_editor_property('static_materials')])
