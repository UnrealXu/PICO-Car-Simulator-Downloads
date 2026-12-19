"""Apply the mobile showroom's vehicle projection and surface finishes."""

import unreal as u
from pathlib import Path
from struct import pack
from zlib import compress, crc32


assets = u.EditorAssetLibrary
materials = u.MaterialEditingLibrary
cabin_root = '/Game/CarConfigurator/VRCabin/'
weather_root = '/Game/CarConfigurator/VRWeather/'


def node(material, kind, x, y):
    return materials.create_material_expression(material, kind, x, y)


def shader(material, description):
    return next(expression for expression in u.ObjectIterator(u.MaterialExpressionCustom)
                if expression.get_outer() == material and expression.get_editor_property('description') == description)


def add_input(target, name, source, output=''):
    pins = list(target.get_editor_property('inputs'))
    if not any(str(pin.get_editor_property('input_name')) == name for pin in pins):
        pin = u.CustomInput()
        pin.set_editor_property('input_name', name)
        target.set_editor_property('inputs', pins + [pin])
    assert materials.connect_material_expressions(source, output, target, name), name


def save(material):
    materials.recompile_material(material)
    assert assets.save_loaded_asset(material, False), material.get_path_name()
    u.log('PICO_FINISH_SAVED ' + material.get_path_name())


def input_names(expression):
    return {str(pin.get_editor_property('input_name')) for pin in expression.get_editor_property('inputs')}


def texture_input(material, expression, pin, texture):
    if pin not in input_names(expression):
        sample = node(material, u.MaterialExpressionTextureObject, 240, 1010)
        sample.set_editor_property('texture', texture)
        sample.set_editor_property('sampler_type', u.MaterialSamplerType.SAMPLERTYPE_COLOR
                                   if texture.get_editor_property('srgb')
                                   else u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        add_input(expression, pin, sample)


def bake_cabin_lighting():
    """Pack the measured dash, side vent and door recess masks in vehicle space."""
    def ease(low, high, value):
        alpha = min(1, max(0, (value - low) / (high - low)))
        return alpha * alpha * (3 - 2 * alpha)

    def band(center, inner, outer, value):
        return 1 - ease(inner, outer, abs(value - center))

    size = 128
    pixels = bytearray()
    for row in range(size):
        forward = -186 + (row + 0.5) * 208 / size
        pixels.append(0)
        for column in range(size):
            side = -96 + (column + 0.5) * 192 / size
            center_vent = band(-65, 2.5, 12, forward) * band(0, 61, 75, side)
            side_vent = band(-30, 3, 13, forward) * ease(49, 71, abs(side))
            door_join = band(73, 2, 14, abs(side)) * band(-106, 37, 75, forward)
            occlusion = 1 - max(0.41 * center_vent, 0.32 * side_vent, 0.32 * door_join)
            windshield = band(0, 62, 83, side) * band(-41, 20, 49, forward)
            pillar_shade = ease(6, 43, side + (forward + 41) * 0.25)
            daylight = windshield * (1 - pillar_shade * 0.66)
            fill = min(1, 0.34 + 0.44 * band(-85, 22, 78, forward) + 0.18 * ease(19, 78, abs(side)))
            pixels.extend(round(channel * 255) for channel in (occlusion, daylight, fill))

    def chunk(kind, data):
        return pack('>I', len(data)) + kind + data + pack('>I', crc32(kind + data))

    path = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / 'PicoShowroomFinish'
    path.mkdir(parents=True, exist_ok=True)
    image = path / 'T_PicoCabinLighting.png'
    image.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', pack('>IIBBBBB', size, size, 8, 2, 0, 0, 0))
                      + chunk(b'IDAT', compress(pixels, 9)) + chunk(b'IEND', b''))
    task = u.AssetImportTask()
    task.set_editor_property('filename', str(image))
    task.set_editor_property('destination_path', cabin_root.rstrip('/'))
    task.set_editor_property('automated', True)
    task.set_editor_property('replace_existing', True)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = assets.load_asset(cabin_root + 'T_PicoCabinLighting')
    assert isinstance(texture, u.Texture2D)
    texture.set_editor_property('srgb', False)
    texture.set_editor_property('compression_settings', u.TextureCompressionSettings.TC_MASKS)
    texture.set_editor_property('mip_gen_settings', u.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    texture.set_editor_property('address_x', u.TextureAddress.TA_CLAMP)
    texture.set_editor_property('address_y', u.TextureAddress.TA_CLAMP)
    assert assets.save_loaded_asset(texture, False)
    return texture


shadow = assets.load_asset(weather_root + 'M_PicoWeatherContactShadow')
opacity = materials.get_material_property_input_node(shadow, u.MaterialProperty.MP_OPACITY)
if not any(str(pin.get_editor_property('input_name')) == 'LocalPoint'
           for pin in opacity.get_editor_property('inputs')):
    position = node(shadow, u.MaterialExpressionWorldPosition, -880, -100)
    local_position = node(shadow, u.MaterialExpressionTransformPosition, -640, -100)
    coordinate = u.MaterialPositionTransformSource
    local_position.set_editor_property('transform_source_type', coordinate.TRANSFORMPOSSOURCE_WORLD)
    local_position.set_editor_property('transform_type', coordinate.TRANSFORMPOSSOURCE_LOCAL)
    assert materials.connect_material_expressions(position, '', local_position, '')
    add_input(opacity, 'LocalPoint', local_position)

    offset = node(shadow, u.MaterialExpressionVectorParameter, -880, 20)
    offset.set_editor_property('parameter_name', 'Sun Projection')
    offset.set_editor_property('default_value', u.LinearColor(56.0, -194.0, 0.0, 0.0))
    local_offset = node(shadow, u.MaterialExpressionTransform, -640, 20)
    local_offset.set_editor_property('transform_source_type', u.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    local_offset.set_editor_property('transform_type', u.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    assert materials.connect_material_expressions(offset, 'RGB', local_offset, '')
    add_input(opacity, 'LocalProjection', local_offset)

    sunlight = node(shadow, u.MaterialExpressionScalarParameter, -640, 290)
    sunlight.set_editor_property('parameter_name', 'Sun Directionality')
    sunlight.set_editor_property('default_value', 1.0)
    add_input(opacity, 'Direct', sunlight)
assert {'UV', 'LocalPoint', 'LocalProjection', 'Direct'} <= {
    str(pin.get_editor_property('input_name')) for pin in opacity.get_editor_property('inputs')
}
if 'WorldProjection' not in input_names(opacity):
    offset = next(expr for expr in u.ObjectIterator(u.MaterialExpressionVectorParameter)
                  if expr.get_outer() == shadow and str(expr.get_editor_property('parameter_name')) == 'Sun Projection')
    add_input(opacity, 'WorldProjection', offset, 'RGB')
    axis = node(shadow, u.MaterialExpressionConstant3Vector, -840, 155)
    axis.set_editor_property('constant', u.LinearColor(1, 0, 0, 0))
    world_axis = node(shadow, u.MaterialExpressionTransform, -620, 155)
    world_axis.set_editor_property('transform_source_type', u.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    world_axis.set_editor_property('transform_type', u.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    assert materials.connect_material_expressions(axis, '', world_axis, '')
    add_input(opacity, 'WorldAxle', world_axis)
opacity.set_editor_property('code', """
    // Convert the local 100 cm plane dimensions back into vehicle-space centimeters.
    half2 scale = half2(10.8, 7.5);
    float2 p = LocalPoint.xy * scale;
    half2 x = normalize(WorldAxle.xy);
    float2 delta = float2(dot(WorldProjection.xy, x), dot(WorldProjection.xy, half2(-x.y, x.x)));
    half2 contact = half2(max(abs(p.x) - 137.0, 0.0) / 71.0, p.y / 86.0);
    half ambient = saturate(1.0 - dot(contact, contact));
    half2 tread = (abs(p) - half2(137.5, 78.8)) / half2(28.0, 16.0);
    half tires = saturate(1.0 - dot(tread, tread));

    // Sweep the body footprint in the sun's direction and feather its far edge.
    float2 stretch = float2(0.0048, 0.0111);
    float2 ray = delta * stretch;
    half along = saturate(dot(p * stretch, ray) / max(dot(ray, ray), 0.0001));
    half2 shape = p - delta * along;
    half body = (1.0 - smoothstep(187.0, 225.0, abs(shape.x)))
        * (1.0 - smoothstep(72.0, 98.0, abs(shape.y)));
    half cast = body * Direct * (0.60 - along * 0.14);
    half border = saturate(min(min(UV.x, 1.0 - UV.x), min(UV.y, 1.0 - UV.y)) * 22.0);
    return max(max(ambient * ambient * 0.32, tires * 0.68), cast) * border;
""")
save(shadow)

paint = assets.load_asset('/Game/References/AutomotiveMats/Masters/M_CarPaint_Master')
salt_flats = assets.load_asset(cabin_root + 'T_PicoSaltFlatsReflection')
assert isinstance(salt_flats, u.TextureCube)
shader(paint, 'Mobile weather roughness').set_editor_property('code', """
    half dry = max(Original, 0.18);
    half wet = max(dry, 0.31);
    return lerp(lerp(dry, wet, saturate(Wet)), 0.81, Cover);
""")
finish = shader(paint, 'Mobile automotive clearcoat reflection')
texture_input(paint, finish, 'ClearcoatProbe', salt_flats)
finish.set_editor_property('code', """
    half3 surfaceNormal = normalize(Normal);
    half nDotV = saturate(dot(surfaceNormal, Eye));
    half grazing = 1.0 - nDotV;
    half3 reflectedRay = 2.0 * nDotV * surfaceNormal - Eye;
    half rain = saturate(Rain);
    half mip = 1.0 + Roughness * 4.5 + rain * 0.75;
    half3 environment = TextureCubeSampleLevel(ClearcoatProbe, ClearcoatProbeSampler, reflectedRay, mip).rgb;
    half3 tinted = min(environment, half3(1, 1, 1)) * lerp(half3(0.19, 0.18, 0.16), half3(0.11, 0.13, 0.17), rain);
    half coat = (0.11 + 0.60 * grazing * grazing) * (1.0 - 0.43 * Roughness);
    // The bright salt flat and sky fill vertical paint even when the direct sun misses it.
    half side = 1.0 - saturate(abs(surfaceNormal.z));
    half sun = saturate(dot(surfaceNormal, half3(-0.18, 0.52, 0.75))) * (1.0 - rain);
    half3 bounceTint = lerp(half3(1.0, 0.93, 0.85), half3(0.74, 0.84, 1.0), rain);
    half3 bodyReflection = Base * ((0.08 + 0.40 * side * side) * (1.0 - 0.56 * rain) * bounceTint + 0.18 * sun);
    return (tinted * coat + bodyReflection) * (1.0 - Cover);
""")
save(paint)

cabin = assets.load_asset(cabin_root + 'M_CabinOpaque')
interior = shader(cabin, 'Windshield daylight and cabin reflections')
if not any(str(pin.get_editor_property('input_name')) == 'SaltFlats'
           for pin in interior.get_editor_property('inputs')):
    texture = assets.load_asset(cabin_root + 'T_PicoSaltFlatsReflection')
    assert isinstance(texture, u.TextureCube)
    probe = node(cabin, u.MaterialExpressionTextureObject, 250, 980)
    probe.set_editor_property('texture', texture)
    probe.set_editor_property('sampler_type', u.MaterialSamplerType.SAMPLERTYPE_COLOR)
    add_input(interior, 'SaltFlats', probe)

cabin_code = """
    float3 local = SurfacePosition - CabinOrigin.xyz;
    half2 nose = CabinForward.xy;
    half side = dot(local.xy, half2(nose.y, -nose.x));
    half forward = dot(local.xy, nose);
    half day = saturate(Daylight);
    half nDotV = saturate(dot(Eye, Normal));
    half3 ray = 2.0 * nDotV * Normal - Eye;
    half skyWeight = saturate(ray.z * 1.55 + 0.19);
    half grazing = 1.0 - nDotV;
    half gloss = 1.0 - saturate(Roughness);

    TintedBase = Base;
    [branch] if (Mirror > 0.5)
    {
        half3 mirrorRay = half3(ray.xy, ray.z * 0.48);
        half3 environment = TextureCubeSampleLevel(SaltFlats, SaltFlatsSampler, mirrorRay, 0.7).rgb;
        half3 tint = lerp(half3(0.37, 0.45, 0.55), half3(0.47, 0.53, 0.60), day);
        return OldEmissive + min(environment, half3(1, 1, 1)) * tint * 0.61 + 0.008;
    }
    [branch] if (Screen > 0.5)
    {
        TintedBase = half3(0.0025, 0.0030, 0.0045);
        half3 environment = TextureCubeSampleLevel(SaltFlats, SaltFlatsSampler, ray, 4.3).rgb;
        half warm = saturate((local.z - 30.0) * 0.018) * (0.15 + 0.85 * grazing) * day;
        return OldEmissive * 0.26 + min(environment, half3(1, 1, 1)) * (0.003 + 0.020 * grazing)
            + warm * half3(0.042, 0.026, 0.014);
    }

    // Match the warm windshield highlight and cooler shaded trim in the PC reference.
    half top = saturate((local.z - 36.0) * 0.067);
    half aperture = saturate((side + 66.0 + 0.33 * (forward + 76.0)) * 0.071);
    half towardGlass = saturate((forward + 143.0) * 0.018);
    half facing = saturate(dot(Normal, half3(-0.19, 0.36, 0.82)) + 0.14);
    half sun = day * top * aperture * towardGlass * facing;
    half3 shade = lerp(half3(0.76, 0.82, 0.90), half3(0.91, 0.95, 1.03), day);
    TintedBase = Base * lerp(shade, half3(1.18, 1.06, 0.94), sun);

    half luma = dot(Base, half3(0.23, 0.63, 0.14));
    half bounce = 0.25 + 0.14 * saturate((local.z + 23.0) * 0.009);
    half3 diffuse = Base * (bounce * half3(0.75, 0.86, 1.06) + half3(0.053, 0.061, 0.069));
    diffuse += sun * (0.080 + 0.24 * saturate(luma * 6.0)) * half3(1.0, 0.80, 0.60);
    half edge = saturate(0.16 + 0.84 * grazing * grazing) * gloss * gloss;
    half3 sky = half3(0.072, 0.122, 0.198) * (0.36 + 0.64 * day);
    return OldEmissive + diffuse + sky * (0.25 + 0.75 * skyWeight) * edge;
"""

optics_path = cabin_root + 'M_CabinOptics'
optics = assets.load_asset(optics_path) if assets.does_asset_exist(optics_path) else assets.duplicate_asset(cabin.get_path_name(), optics_path)
assert optics
shader(optics, 'Windshield daylight and cabin reflections').set_editor_property('code', cabin_code)
save(optics)
live_path = cabin_root + 'M_PicoLiveRearview'
live = assets.load_asset(live_path) if assets.does_asset_exist(live_path) else assets.duplicate_asset(optics_path, live_path)
assert live
rearview = shader(live, 'Windshield daylight and cabin reflections')
if 'LiveRearview' not in input_names(rearview):
    capture = node(live, u.MaterialExpressionTextureObjectParameter, 240, 1140)
    capture.set_editor_property('parameter_name', 'Rearview Capture')
    capture.set_editor_property('texture', assets.load_asset('/Engine/EngineResources/DefaultTexture'))
    capture.set_editor_property('sampler_type', u.MaterialSamplerType.SAMPLERTYPE_COLOR)
    add_input(rearview, 'LiveRearview', capture)
rearview.set_editor_property('code', """
    float3 local = SurfacePosition - CabinOrigin.xyz;
    half2 nose = CabinForward.xy;
    half side = dot(local.xy, half2(nose.y, -nose.x));
    // Map the video over the measured 24.4 by 6.3 cm factory mirror face.
    half2 uv = saturate(half2(0.5 + side / 24.4, 0.5 - (local.z - 86.6) / 6.3));
    half3 scene = Texture2DSample(LiveRearview, LiveRearviewSampler, uv).rgb;
    TintedBase = half3(0.003, 0.004, 0.005);
    return scene * half3(0.50, 0.55, 0.60) + 0.006;
""")
save(live)
for optics_instance in ('MI_Miror', 'MI_Plastic_Glossy_Infotainment'):
    instance = assets.load_asset(cabin_root + optics_instance)
    materials.set_material_instance_parent(instance, optics)
    materials.update_material_instance(instance)
    assert assets.save_loaded_asset(instance, False)

# The dashboard, seats, doors and trim never sample the cubemap.
opaque_inputs = [pin for pin in interior.get_editor_property('inputs')
                 if str(pin.get_editor_property('input_name')) not in {'Mirror', 'Screen', 'SaltFlats'}]
interior.set_editor_property('inputs', opaque_inputs)
cabin_mask = bake_cabin_lighting()
finish_code = """
    float3 local = SurfacePosition - CabinOrigin.xyz;
    half2 nose = CabinForward.xy;
    half side = dot(local.xy, half2(nose.y, -nose.x));
    half forward = dot(local.xy, nose);
    half2 uv = (half2(side, forward) + half2(96, 186)) / half2(192, 208);
    half3 mask = Texture2DSample(CabinLightMask, CabinLightMaskSampler, saturate(uv)).rgb;
    half day = saturate(Daylight);
    half leather = Finish.x;
    half metal = Finish.y;
    half wood = Finish.z;
    // The windshield lights the top of the dash. The tilted gauge recess stays shaded.
    half up = smoothstep(0.24, 0.87, ShapeNormal.z);
    half sun = day * mask.g * up * saturate((local.z - 42.0) * 0.071);
    half occlusion = lerp(mask.r, 1.0, sun * 0.72);
    // Keep black leather and polished trim dark outside their reflected highlights.
    half diffuseWeight = 1.0 - leather * 0.21 - metal * 0.49;
    // Lift the original veneer texture out of the mobile ambient shadow without painting over its grain.
    half3 surfaceColor = Base;
    [branch] if (wood > 0.001)
    {
        half3 veneer = sqrt(saturate(Base)) * half3(1.14, 0.88, 0.67);
        surfaceColor = lerp(Base, veneer, wood * (0.58 + 0.42 * day));
    }
    TintedBase = surfaceColor * occlusion * diffuseWeight * lerp(half3(0.91, 0.97, 1.08), half3(1.26, 1.15, 1.01), sun);

    half gloss = 1.0 - saturate(Roughness);
    half nDotV = saturate(dot(Eye, Normal));
    half grazing = 1.0 - nDotV;
    half3 reflected = 2.0 * nDotV * Normal - Eye;
    half luma = dot(Base, half3(0.23, 0.63, 0.14));
    half skyFill = mask.b * (0.42 + 0.58 * saturate(0.55 + ShapeNormal.z * 0.5));
    half3 bounce = lerp(half3(0.68, 0.78, 0.94), half3(1.21, 0.91, 0.66), wood * day);
    half3 indirect = (surfaceColor * bounce + half3(0.011, 0.018, 0.030))
        * skyFill * (0.58 + 0.42 * day) * diffuseWeight;
    half3 daylight = sun * (0.29 + luma * 0.48) * half3(1.0, 0.83, 0.63)
        * (1.0 - 0.67 * leather - 0.80 * metal);
    half sky = saturate(reflected.z * 1.55 + 0.21);
    half rim = grazing * grazing;
    half warm = saturate(dot(reflected, half3(-0.25, 0.865, 0.433)));
    half warm4 = warm * warm * warm * warm;
    half skyEdge = sky * (0.13 + 0.87 * rim);
    half3 reflections = half3(0.055, 0.086, 0.141) * skyEdge * gloss +
        half3(0.31, 0.214, 0.139) * (warm4 * warm4) * day * (0.17 + 0.83 * rim)
        * (0.22 + 0.78 * leather + 0.70 * metal);
    // The original sampled normal map drives both the grain and the highlight edges.
    half grain = dot(Normal - ShapeNormal, half3(-0.32, 0.28, 0.76));
    reflections *= (1.0 + leather * clamp(grain * 1.35, -0.34, 0.42));
    return OldEmissive + (indirect + daylight + reflections) * occlusion;
"""


def apply_cabin_finish(material, expression):
    texture_input(material, expression, 'CabinLightMask', cabin_mask)
    if 'ShapeNormal' not in input_names(expression):
        add_input(expression, 'ShapeNormal', node(material, u.MaterialExpressionVertexNormalWS, 240, 1120))
    if 'Finish' not in input_names(expression):
        surface = node(material, u.MaterialExpressionVectorParameter, 250, 1240)
        surface.set_editor_property('parameter_name', 'Cabin Finish')
        surface.set_editor_property('default_value', u.LinearColor(0, 0, 0, 0))
        add_input(expression, 'Finish', surface, 'RGB')
    expression.set_editor_property('code', finish_code)
    save(material)


apply_cabin_finish(cabin, interior)

for name in ('MI_Plastic_SmallGrain_Black', 'MI_Plastic_SmallGrain_Black2'):
    destination = cabin_root + name
    original = '/Game/References/AutomotiveMats/Materials/Interior/Plastic/' + name
    instance = assets.load_asset(destination) if assets.does_asset_exist(destination) else assets.duplicate_asset(original, destination)
    assert instance
    materials.set_material_instance_parent(instance, cabin)
    materials.update_material_instance(instance)
    assert assets.save_loaded_asset(instance, False)
    u.log('PICO_FINISH_SAVED ' + instance.get_path_name())

for path in assets.list_assets(cabin_root.rstrip('/'), recursive=False, include_folder=False):
    name = path.rsplit('/', 1)[-1].split('.')[0]
    chrome = name in ('MI_Metal_Chrome_01', 'MI_Metal_Chrome_02')
    brushed = name in ('MI_Metal_Frosted_Int', 'MI_Metal_Steel_SandBlast')
    is_leather = name.startswith('MI_Leather')
    if is_leather:
        authored = assets.load_asset('/Game/References/AutomotiveMats/Materials/Interior/Leather/' + name)
        assert authored
        roughness_range = tuple(materials.get_material_instance_scalar_parameter_value(authored, parameter)
                                for parameter in ('Roughness Min', 'Roughness Max'))
        finish = (1.0, 0.0, 0.0)
    elif name == 'MI_Plastic_Leather_Black':
        roughness_range = (0.52, 0.73)
        finish = (0.42, 0.0, 0.0)
    elif chrome or brushed:
        roughness_range = (0.22, 0.36) if chrome else (0.40, 0.58)
        finish = (0.0, 1.0 if chrome else 0.60, 0.0)
    elif name.startswith('MI_Wood_Oak_Veneer'):
        roughness_range = None
        finish = (0.0, 0.0, 1.0)
    else:
        continue
    finish_instance = assets.load_asset(path)
    if is_leather:
        # Pair the original texture set with the mobile shading path.
        materials.set_material_instance_parent(finish_instance, cabin)
        for parameter in ('Color Map', 'Normal Map', 'Roughness Map'):
            texture = materials.get_material_instance_texture_parameter_value(authored, parameter)
            assert texture, (name, parameter)
            materials.set_material_instance_texture_parameter_value(finish_instance, parameter, texture)
        authored_scalars = {str(key) for key in materials.get_scalar_parameter_names(authored)}
        for parameter in ('Normal Intensity', 'UV Tile U', 'UV Tile V', 'UV Offset U', 'UV Offset V'):
            if parameter in authored_scalars:
                value = materials.get_material_instance_scalar_parameter_value(authored, parameter)
                materials.set_material_instance_scalar_parameter_value(finish_instance, parameter, value)
    materials.set_material_instance_vector_parameter_value(finish_instance, 'Cabin Finish', u.LinearColor(*finish, 0))
    if roughness_range:
        for parameter, value in zip(('Roughness Min', 'Roughness Max'), roughness_range):
            materials.set_material_instance_scalar_parameter_value(finish_instance, parameter, value)
    materials.update_material_instance(finish_instance)
    assert assets.save_loaded_asset(finish_instance, False)

dial_path = cabin_root + 'M_PicoPrintedDial'
dial_ink = assets.load_asset(dial_path) if assets.does_asset_exist(dial_path) else u.AssetToolsHelpers.get_asset_tools().create_asset(
    'M_PicoPrintedDial', cabin_root.rstrip('/'), u.Material, u.MaterialFactoryNew())
assert dial_ink
dial_ink.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
emissive = u.MaterialProperty.MP_EMISSIVE_COLOR
if not materials.get_material_property_input_node(dial_ink, emissive):
    ambient = node(dial_ink, u.MaterialExpressionVectorParameter, -470, 0)
    ambient.set_editor_property('parameter_name', 'Printed Reflection')
    ambient.set_editor_property('default_value', u.LinearColor(0.20, 0.22, 0.26, 1.0))
    assert materials.connect_material_property(ambient, 'RGB', emissive)
save(dial_ink)
