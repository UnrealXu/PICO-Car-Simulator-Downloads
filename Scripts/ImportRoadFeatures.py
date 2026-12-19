"""Cook sign artwork and mobile tunnel lighting materials with the project."""
from pathlib import Path

import unreal as ue

root = '/Game/CarConfigurator/VRWeather/Roads'
assets = ue.EditorAssetLibrary
edit = ue.MaterialEditingLibrary
factory = ue.AssetToolsHelpers.get_asset_tools()
texture_path = root + '/T_RoadSigns'
source = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / 'Road216/T_RoadSigns.png'
manager = ue.InterchangeManager.get_interchange_manager_scripted()
args = ue.ImportAssetParameters()
args.set_editor_property('is_automated', True)
assert manager.import_asset(root, manager.create_source_data(str(source)), args)
atlas = assets.load_asset(texture_path)
assert atlas
atlas.set_editor_property('address_x', ue.TextureAddress.TA_CLAMP)
atlas.set_editor_property('address_y', ue.TextureAddress.TA_CLAMP)
assert assets.save_loaded_asset(atlas, False)


def material(name, unlit=False):
    path = root + '/' + name
    if assets.does_asset_exist(path):
        return None
    asset = factory.create_asset(name, root, ue.Material, ue.MaterialFactoryNew())
    if unlit:
        asset.set_editor_property('shading_model', ue.MaterialShadingModel.MSM_UNLIT)
    return asset


def literal(asset, value, output, y):
    scalar = not isinstance(value, tuple)
    node = edit.create_material_expression(asset, ue.MaterialExpressionConstant if scalar else ue.MaterialExpressionConstant3Vector, -480, y)
    node.set_editor_property('r' if scalar else 'constant', value if scalar else ue.LinearColor(*value, 1))
    assert edit.connect_material_property(node, '', output)


def finish(asset):
    edit.recompile_material(asset)
    assert assets.save_loaded_asset(asset, False)


if signs := material('M_RoadSigns', True):
    texture = edit.create_material_expression(signs, ue.MaterialExpressionTextureSample, -450, 0)
    texture.set_editor_property('texture', atlas)
    assert edit.connect_material_property(texture, 'RGB', ue.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(signs)

if lamp := material('M_TunnelLamp', True):
    lamp.set_editor_property('used_with_instanced_static_meshes', True)
    literal(lamp, (1.35, 1.14, .83), ue.MaterialProperty.MP_EMISSIVE_COLOR, 0)
    finish(lamp)

for name, base, glow in (('M_TunnelConcrete', (.066,.071,.078), .19), ('M_TunnelRoad', (.032,.037,.044), .08)):
    if asset := material(name):
        literal(asset, base, ue.MaterialProperty.MP_BASE_COLOR, -190)
        literal(asset, .89, ue.MaterialProperty.MP_ROUGHNESS, -80)
        uv = edit.create_material_expression(asset, ue.MaterialExpressionTextureCoordinate, -650, 150)
        pool = edit.create_material_expression(asset, ue.MaterialExpressionCustom, -350, 150)
        arg = ue.CustomInput()
        arg.set_editor_property('input_name', 'UV')
        pool.set_editor_property('inputs', [arg])
        pool.set_editor_property('output_type', ue.CustomMaterialOutputType.CMOT_FLOAT3)
        pool.set_editor_property('code', f'''
            float along = abs(frac(UV.x / 16.0 + 0.5) - 0.5) * 2.0;
            float lamps = 1.0 - smoothstep(0.0, 0.86, along);
            float threshold = 1.0 + 1.18 * (1.0 - smoothstep(2.0, 34.0, UV.y));
            return float3(1.0, 0.88, 0.71) * (0.025 + {glow} * lamps) * threshold;
        ''')
        assert edit.connect_material_expressions(uv, '', pool, 'UV')
        assert edit.connect_material_property(pool, '', ue.MaterialProperty.MP_EMISSIVE_COLOR)
        finish(asset)
print('ROAD216_ASSETS_READY')
