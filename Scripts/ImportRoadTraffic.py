"""Import the road-traffic proxy and assign opaque mobile-friendly surfaces."""
from pathlib import Path

import unreal as ue


assets = ue.EditorAssetLibrary
editing = ue.MaterialEditingLibrary
folder = '/Game/CarConfigurator/VRWeather/Traffic'
source = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / 'VehicleComparison/Traffic215'


def import_mesh(kind):
    mesh_path = folder + '/SM_RoadTraffic' + kind
    if assets.does_asset_exist(mesh_path):
        return assets.load_asset(mesh_path)
    stage = folder + '/Import' + kind
    manager = ue.InterchangeManager.get_interchange_manager_scripted()
    pipeline = ue.new_object(ue.InterchangeGenericAssetsPipeline)
    pipeline.get_editor_property('mesh_pipeline').set_editor_property('combine_static_meshes', True)
    pipeline.get_editor_property('common_meshes_properties').set_editor_property('bake_meshes', True)
    args = ue.ImportAssetParameters()
    args.set_editor_property('is_automated', True)
    args.set_editor_property('override_pipelines', [ue.SoftObjectPath(pipeline.get_path_name())])
    assert manager.import_asset(stage, manager.create_source_data(str(source / f'RoadTraffic{kind}.glb')), args)
    meshes = [candidate for path in assets.list_assets(stage, recursive=True)
              if isinstance(candidate := assets.load_asset(path), ue.StaticMesh)]
    assert len(meshes) == 1
    assert assets.rename_loaded_asset(meshes[0], mesh_path)
    return meshes[0]


def color(material, value, x, y):
    node = editing.create_material_expression(material, ue.MaterialExpressionConstant3Vector, x, y)
    node.set_editor_property('constant', ue.LinearColor(*value, 1.0))
    return node


def scalar(material, value, output, y):
    node = editing.create_material_expression(material, ue.MaterialExpressionConstant, -280, y)
    node.set_editor_property('r', value)
    editing.connect_material_property(node, '', output)


def surface(name, rgb, roughness, metallic=0.0, emission=None):
    asset_name = 'M_RoadTraffic' + name
    path = folder + '/' + asset_name
    if assets.does_asset_exist(path):
        material = assets.load_asset(path)
        if not material.get_editor_property('used_with_instanced_static_meshes'):
            material.set_editor_property('used_with_instanced_static_meshes', True)
            editing.recompile_material(material)
            assert assets.save_loaded_asset(material, False)
        return material
    material = ue.AssetToolsHelpers.get_asset_tools().create_asset(asset_name, folder, ue.Material, ue.MaterialFactoryNew())
    material.set_editor_property('used_with_instanced_static_meshes', True)
    base = color(material, rgb, -520, 0)
    if name == 'Paint':
        hue = editing.create_material_expression(material, ue.MaterialExpressionPerInstanceRandom, -520, 220)
        lerp = editing.create_material_expression(material, ue.MaterialExpressionLinearInterpolate, -260, 0)
        editing.connect_material_expressions(base, '', lerp, 'A')
        editing.connect_material_expressions(color(material, (.56, .50, .39), -520, 110), '', lerp, 'B')
        editing.connect_material_expressions(hue, '', lerp, 'Alpha')
        base = lerp
    editing.connect_material_property(base, '', ue.MaterialProperty.MP_BASE_COLOR)
    scalar(material, roughness, ue.MaterialProperty.MP_ROUGHNESS, 125)
    scalar(material, metallic, ue.MaterialProperty.MP_METALLIC, 205)
    if emission:
        editing.connect_material_property(color(material, emission, -280, 290), '', ue.MaterialProperty.MP_EMISSIVE_COLOR)
    editing.recompile_material(material)
    assert assets.save_loaded_asset(material, False)
    return material


def contact_shadow():
    name = 'M_RoadTrafficContact'
    if assets.does_asset_exist(folder + '/' + name):
        return
    material = ue.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, ue.Material, ue.MaterialFactoryNew())
    material.set_editor_property('used_with_instanced_static_meshes', True)
    material.set_editor_property('shading_model', ue.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('blend_mode', ue.BlendMode.BLEND_TRANSLUCENT)
    uv = editing.create_material_expression(material, ue.MaterialExpressionTextureCoordinate, -620, 100)
    opacity = editing.create_material_expression(material, ue.MaterialExpressionCustom, -300, 100)
    opacity.set_editor_property('output_type', ue.CustomMaterialOutputType.CMOT_FLOAT1)
    opacity.set_editor_property('code', 'float2 p = abs(UV * 2 - 1); return 0.48 * (1 - smoothstep(.42, 1, max(p.x, p.y)));')
    parameter = ue.CustomInput()
    parameter.set_editor_property('input_name', 'UV')
    opacity.set_editor_property('inputs', [parameter])
    assert editing.connect_material_expressions(uv, '', opacity, 'UV')
    assert editing.connect_material_property(opacity, '', ue.MaterialProperty.MP_OPACITY)
    editing.recompile_material(material)
    assert assets.save_loaded_asset(material, False)


surfaces = {
    'Paint': surface('Paint', (.026, .095, .19), .30, .34),
    'Glass': surface('Glass', (.025, .042, .055), .20, .28),
    'Dark': surface('Dark', (.027, .03, .036), .59),
    'Trim': surface('Trim', (.38, .43, .48), .33, .62),
    'Headlamp': surface('Headlamp', (.46, .55, .70), .31, .12, (.26, .35, .46)),
    'RearLamp': surface('RearLamp', (.28, .016, .009), .35, .12, (.25, .016, .008)),
    'Cargo': surface('Cargo', (.54, .58, .63), .44, .20),
}
contact_shadow()
for kind in ('Sedan', 'Van', 'Truck'):
    mesh = import_mesh(kind)
    for index, slot in enumerate(mesh.get_editor_property('static_materials')):
        name = str(slot.material_slot_name).removesuffix('_0')
        assert name in surfaces, name
        mesh.set_material(index, surfaces[name])
    assert 2300 <= mesh.get_num_triangles(0) <= 7000, mesh.get_num_triangles(0)
    assert assets.save_loaded_asset(mesh, False)
    print('ROAD_TRAFFIC_ASSET', kind, mesh.get_bounds(), mesh.get_num_triangles(0), mesh.get_num_sections(0))
