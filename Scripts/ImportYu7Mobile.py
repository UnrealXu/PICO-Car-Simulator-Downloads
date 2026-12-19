"""Import the Android-only YU7 mesh and build lightweight Mobile Forward materials."""
from pathlib import Path

import unreal as u


assets = u.EditorAssetLibrary
ed = u.MaterialEditingLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
folder = '/Game/CarConfigurator/VehicleComparison/YU7/Mobile'
mesh_path = folder + '/SM_YU7_Mobile'
source = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / 'VehicleComparison/Yu7MobileSource'
weather = assets.load_asset('/Game/UltraDynamicSky/Materials/Weather/UltraDynamicWeather_Parameters')


def create(material, cls, x, y, **properties):
    expression = ed.create_material_expression(material, cls, x, y)
    for key, value in properties.items():
        expression.set_editor_property(key, value)
    return expression


def connect(source_node, target, pin, output=''):
    assert ed.connect_material_expressions(source_node, output, target, pin), (source_node, target, pin)


def material(name, *, unlit=False, translucent=False, two_sided=True):
    existing = assets.load_asset(folder + '/' + name) if assets.does_asset_exist(folder + '/' + name) else None
    result = existing or tools.create_asset(name, folder, u.Material, u.MaterialFactoryNew())
    ed.delete_all_material_expressions(result)
    result.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT if unlit else u.MaterialShadingModel.MSM_DEFAULT_LIT)
    result.set_editor_property('two_sided', two_sided)
    result.set_editor_property('blend_mode', u.BlendMode.BLEND_TRANSLUCENT if translucent else u.BlendMode.BLEND_OPAQUE)
    return result


def output(node, prop, pin=''):
    assert ed.connect_material_property(node, pin, prop), prop


def scalar(mat, value, prop):
    node = create(mat, u.MaterialExpressionConstant, -200, 160, r=value)
    output(node, prop)


def code(mat, label, hlsl, pins, return_type=u.CustomMaterialOutputType.CMOT_FLOAT3):
    node = create(mat, u.MaterialExpressionCustom, -580, -100, description=label, code=hlsl, output_type=return_type)
    inputs = []
    for name in pins:
        value = u.CustomInput()
        value.set_editor_property('input_name', name)
        inputs.append(value)
    node.set_editor_property('inputs', inputs)
    for name, value in pins.items():
        origin, port = value if isinstance(value, tuple) else (value, '')
        connect(origin, node, name, port)
    return node


def clouds(mat):
    return create(mat, u.MaterialExpressionCollectionParameter, -950, 240,
                  collection=weather, parameter_name='Cloud Coverage')


def save(mat):
    ed.recompile_material(mat)
    assert assets.save_loaded_asset(mat, False)


if not assets.does_asset_exist(mesh_path):
    manager = u.InterchangeManager.get_interchange_manager_scripted()
    pipeline = u.new_object(u.InterchangeGenericAssetsPipeline)
    pipeline.set_editor_property('import_offset_uniform_scale', 105.5)
    pipeline.get_editor_property('mesh_pipeline').set_editor_property('combine_static_meshes', True)
    pipeline.get_editor_property('common_meshes_properties').set_editor_property('bake_meshes', True)
    params = u.ImportAssetParameters()
    params.set_editor_property('is_automated', True)
    params.set_editor_property('override_pipelines', [u.SoftObjectPath(pipeline.get_path_name())])
    assert manager.import_asset(folder, manager.create_source_data(str(source / 'YU7_Mobile.glb')), params)
    meshes = [asset for path in assets.list_assets(folder, recursive=True)
              if isinstance(asset := assets.load_asset(path), u.StaticMesh)]
    assert len(meshes) == 1, [mesh.get_name() for mesh in meshes]
    assert assets.rename_loaded_asset(meshes[0], mesh_path)

atlas_path = folder + '/T_YU7_CabinAtlas'
if not assets.does_asset_exist(atlas_path):
    task = u.AssetImportTask()
    task.set_editor_property('filename', str(source / 'T_YU7_CabinAtlas.png'))
    task.set_editor_property('destination_path', folder)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', True)
    tools.import_asset_tasks([task])
atlas = assets.load_asset(atlas_path)
assert atlas and atlas.get_editor_property('srgb')

cabin = material('M_Yu7MobileCabin')
sample = create(cabin, u.MaterialExpressionTextureSample, -1180, -190, texture=atlas,
                sampler_type=u.MaterialSamplerType.SAMPLERTYPE_COLOR)
world_position = create(cabin, u.MaterialExpressionWorldPosition, -1180, 40)
position = create(cabin, u.MaterialExpressionTransformPosition, -940, 40,
                  transform_source_type=u.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD,
                  transform_type=u.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
connect(world_position, position, '')
normal = create(cabin, u.MaterialExpressionPixelNormalWS, -930, 150)
fill = code(cabin, 'Daylight through the windshield and original screen illumination', '''
    // The atlas alpha only marks the authored center display; its color is unchanged.
    half screen = smoothstep(0.10, 0.85, Mask);
    half daylight = 1.0 - saturate(Cloud) * 0.68;
    half high = saturate((Local.z - 68.0) * 0.028);
    half forward = saturate((Local.y + 48.0) * 0.014);
    half sun = high * forward * saturate(Normal.z * 1.45 + 0.13) * daylight;
    half3 bounce = half3(0.36, 0.37, 0.40) + daylight * half3(0.15, 0.13, 0.11);
    bounce += sun * half3(0.39, 0.30, 0.22);
    half3 display = Color * half3(0.78, 1.22, 1.58) + half3(0.001, 0.006, 0.013);
    return lerp(Color * bounce, display, screen);
''', {'Color': (sample, 'RGB'), 'Mask': (sample, 'A'), 'Local': position, 'Normal': normal, 'Cloud': clouds(cabin)})
output(sample, u.MaterialProperty.MP_BASE_COLOR, 'RGB')
output(fill, u.MaterialProperty.MP_EMISSIVE_COLOR)
scalar(cabin, 0.12, u.MaterialProperty.MP_METALLIC)
scalar(cabin, 0.49, u.MaterialProperty.MP_ROUGHNESS)
scalar(cabin, 0.30, u.MaterialProperty.MP_SPECULAR)
save(cabin)

paint = material('M_Yu7MobilePaint', two_sided=False)
green = create(paint, u.MaterialExpressionConstant3Vector, -950, 120, constant=u.LinearColor(0.002, 0.26, 0.043))
normal = create(paint, u.MaterialExpressionPixelNormalWS, -940, -110)
eye = create(paint, u.MaterialExpressionCameraVectorWS, -940, 5)
coat = code(paint, 'Broad environmental highlight on vehicle paint', '''
    half ndv = saturate(dot(Normal, Eye));
    half grazing = 1.0 - ndv;
    half reflectedZ = 2.0 * ndv * Normal.z - Eye.z;
    half sky = smoothstep(-0.12, 0.68, reflectedZ);
    half horizon = 1.0 - smoothstep(0.02, 0.49, abs(reflectedZ - 0.13));
    half strength = (0.13 + 0.87 * grazing * grazing) * (1.0 - 0.32 * saturate(Cloud));
    half3 reflection = lerp(half3(0.055, 0.060, 0.052), half3(0.16, 0.23, 0.32), sky);
    return 0.68 * strength * (reflection + horizon * half3(0.062, 0.070, 0.083))
        + Color * (0.17 + 0.13 * sky);
''', {'Normal': normal, 'Eye': eye, 'Cloud': clouds(paint), 'Color': green})
output(green, u.MaterialProperty.MP_BASE_COLOR)
output(coat, u.MaterialProperty.MP_EMISSIVE_COLOR)
scalar(paint, 0.36, u.MaterialProperty.MP_METALLIC)
scalar(paint, 0.19, u.MaterialProperty.MP_ROUGHNESS)
scalar(paint, 0.50, u.MaterialProperty.MP_SPECULAR)
save(paint)

mirror = material('M_Yu7MobileMirror', unlit=True)
reflection = create(mirror, u.MaterialExpressionReflectionVectorWS, -1080, -130)
cube = create(mirror, u.MaterialExpressionTextureObject, -880, -130,
              sampler_type=u.MaterialSamplerType.SAMPLERTYPE_COLOR,
              texture=assets.load_asset('/Game/CarConfigurator/VRCabin/T_PicoSaltFlatsReflection'))
reflected = code(mirror, 'Baked salt flats reflection', '''
    half3 radiance = TextureCubeSampleLevel(Env, EnvSampler, Ray, 0.4).rgb;
    return max(radiance * half3(0.56, 0.65, 0.71) * (1.0 - 0.45 * saturate(Cloud)), 0.014);
''', {'Env': cube, 'Ray': reflection, 'Cloud': clouds(mirror)})
output(reflected, u.MaterialProperty.MP_EMISSIVE_COLOR)
save(mirror)


def glass(name, face_opacity, edge_opacity):
    mat = material(name, unlit=True, translucent=True)
    angle = create(mat, u.MaterialExpressionFresnel, -930, -100, exponent=3.0, base_reflect_fraction=0.0)
    tint = code(mat, 'Tint and reflected sky from the glass angle', '''
        return lerp(half3(0.018, 0.028, 0.036), half3(0.18, 0.23, 0.31), Angle);
    ''', {'Angle': angle})
    opacity = code(mat, 'Angle-dependent glass opacity',
                   f'return lerp({face_opacity:.4f}, {edge_opacity:.4f}, Angle);',
                   {'Angle': angle}, u.CustomMaterialOutputType.CMOT_FLOAT1)
    output(tint, u.MaterialProperty.MP_EMISSIVE_COLOR)
    output(opacity, u.MaterialProperty.MP_OPACITY)
    save(mat)
    return mat


windows = glass('M_Yu7MobileWindows', 0.085, 0.30)
lamps = glass('M_Yu7MobileLampCover', 0.11, 0.44)
mesh = assets.load_asset(mesh_path)
original_mesh = assets.load_asset('/Game/CarConfigurator/VehicleComparison/YU7/SM_YU7')
original_slots = {str(slot.material_slot_name): slot.material_interface
                  for slot in original_mesh.get_editor_property('static_materials')}
replacements = {'YU7_CabinAtlas': cabin, 'CarPaint': paint, 'Mirrors': mirror,
                'Windows': windows, 'D_Glass': windows, 'Light_Glass': lamps}
editor = u.get_editor_subsystem(u.StaticMeshEditorSubsystem)
nanite = mesh.get_editor_property('nanite_settings')
if nanite.get_editor_property('enabled'):
    nanite.set_editor_property('enabled', False)
    editor.set_nanite_settings(mesh, nanite, True)
options = u.StaticMeshReductionOptions()
options.set_editor_property('auto_compute_lod_screen_size', False)
lods = []
for ratio, screen in ((1.0, 1.0), (0.36, 0.54), (0.25, 0.32)):
    level = u.StaticMeshReductionSettings()
    level.set_editor_property('percent_triangles', ratio)
    level.set_editor_property('screen_size', screen)
    lods.append(level)
options.set_editor_property('reduction_settings', lods)
assert editor.set_lods(mesh, options) == len(lods)
mesh.set_minimum_lod_for_platform('Android', 1)
for index, slot in enumerate(mesh.get_editor_property('static_materials')):
    name = str(slot.material_slot_name)
    surface = replacements.get(name) or original_slots.get(name)
    assert surface, f'No source material for {name}'
    if slot.material_interface != surface:
        mesh.set_material(index, surface)
slots = {str(slot.material_slot_name): slot.material_interface for slot in mesh.get_editor_property('static_materials')}
assert set(replacements) <= set(slots) and all(slots.values()), slots
assert assets.save_directory(folder, only_if_is_dirty=True, recursive=True)
print('YU7_MOBILE_READY', mesh.get_path_name(), mesh.get_bounds(),
      [mesh.get_num_triangles(index) for index in range(mesh.get_num_lods())], len(slots),
      {name: surface.get_path_name() for name, surface in slots.items()})
