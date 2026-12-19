"""Build lightweight visionOS-style Obsidian Glass spatial UI materials for PICO."""
import unreal as u

ROOT = '/Game/CarConfigurator/VRInput'
GLASS_PATH = ROOT + '/M_SpatialGlassPanel'
RAY_PATH = ROOT + '/M_SpatialRayBeam'
BASE_WIDGET_MAT = '/Engine/EngineMaterials/Widget3DPassThrough'

ed = u.MaterialEditingLibrary
assets = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()


def wire(src, output_name, dst, input_name):
    ok = ed.connect_material_expressions(src, output_name, dst, input_name)
    if not ok:
        raise RuntimeError(f'Cannot wire {src.get_name()}.{output_name} -> {dst.get_name()}.{input_name}')


def build_glass_panel_material():
    if assets.does_asset_exist(GLASS_PATH):
        assert assets.delete_asset(GLASS_PATH), f'Failed to delete old {GLASS_PATH}'
    mat = assets.duplicate_asset(BASE_WIDGET_MAT, GLASS_PATH)
    assert mat is not None, f'Failed to duplicate {BASE_WIDGET_MAT}'

    mat.set_editor_property('blend_mode', u.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property('two_sided', True)

    orig_emissive = ed.get_material_property_input_node(mat, u.MaterialProperty.MP_EMISSIVE_COLOR)
    orig_emissive_out = ed.get_material_property_input_node_output_name(mat, u.MaterialProperty.MP_EMISSIVE_COLOR)
    orig_opacity = ed.get_material_property_input_node(mat, u.MaterialProperty.MP_OPACITY)
    orig_opacity_out = ed.get_material_property_input_node_output_name(mat, u.MaterialProperty.MP_OPACITY)
    assert orig_emissive is not None and orig_opacity is not None, 'Unexpected Widget3DPassThrough graph'

    create = lambda cls, x, y: ed.create_material_expression(mat, cls, x, y)

    # HoverUV: X,Y = normalized gaze hit UV [0..1], Z = smooth hover strength [0..1], W = pinch pulse [0..1]
    hover_uv = create(u.MaterialExpressionVectorParameter, 280, 260)
    hover_uv.set_editor_property('parameter_name', 'HoverUV')
    hover_uv.set_editor_property('default_value', u.LinearColor(-10.0, -10.0, 0.0, 0.0))

    # GlassParams: X = fresnel rim strength, Y = studio top sheen strength, Z = gaze spotlight strength, W = reserved
    glass_params = create(u.MaterialExpressionVectorParameter, 280, 480)
    glass_params.set_editor_property('parameter_name', 'GlassParams')
    glass_params.set_editor_property('default_value', u.LinearColor(1.0, 1.0, 1.0, 0.0))

    uv = create(u.MaterialExpressionTextureCoordinate, 280, 680)
    cam_vec = create(u.MaterialExpressionCameraVectorWS, 280, 820)
    norm_ws = create(u.MaterialExpressionVertexNormalWS, 280, 960)

    custom = create(u.MaterialExpressionCustom, 680, 220)
    custom.set_editor_property('description', 'VisionOS Obsidian Glass Optical Layer')
    custom.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT4)

    pins = []
    for name in ('BaseRGB', 'BaseAlpha', 'UV', 'HoverUV', 'GlassParams', 'CamVec', 'NormalWS'):
        pin = u.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    custom.set_editor_property('inputs', pins)

    hlsl = r"""
float3 baseRGB = BaseRGB;
float alpha = saturate(BaseAlpha);

// Restrict optical glass layer to actual panel pixels inside rounded corners
float glassMask = smoothstep(0.06, 0.30, alpha);

// 1. View-dependent grazing Fresnel sheen (light glides smoothly across obsidian glass as head moves)
float NdotV = saturate(abs(dot(normalize(NormalWS), normalize(CamVec))));
float fresnel = pow(1.0 - NdotV, 2.5);

// 2. Overhead showroom softbox reflection along upper glass lip + soft bottom edge bounce
float topGlow = exp(-UV.y * 5.8) * (0.68 + 0.32 * sin(UV.x * 3.14159));
float bottomBounce = exp(-(1.0 - UV.y) * 14.0) * 0.28;

// 3. Delicate diagonal specular reflection sweep
float diagSheen = exp(-pow((UV.x * 0.62 + UV.y * 0.92 - 0.34) * 3.3, 2.0));

// 4. Apple Vision Pro gaze-tracked specular spotlight & pinch ripple ring
float2 d = UV - HoverUV.xy;
float dist = length(d);
float spot = exp(-dist * dist * 20.0) * HoverUV.z * GlassParams.z;
float ripple = exp(-pow((dist - 0.075) * 28.0, 2.0)) * HoverUV.w * GlassParams.z;

// 5. Ultra-fine frosted obsidian micro-grain (prevents dark translucent banding)
float grain = frac(sin(dot(floor(UV * 680.0), float2(12.9898, 78.233))) * 43758.5453) - 0.5;

// Keep dark smoked glass surfaces luminous without washing out bright text/white active pills
float luma = dot(baseRGB, float3(0.299, 0.587, 0.114));
float darkSurface = saturate(1.0 - smoothstep(0.38, 0.84, luma));

float3 coolIce = float3(0.76, 0.85, 1.0);
float3 warmPlatinum = float3(0.99, 0.92, 0.80);

float3 optical = float3(0.0, 0.0, 0.0);
optical += coolIce * (fresnel * 0.13 * GlassParams.x * darkSurface);
optical += float3(0.90, 0.94, 1.0) * (topGlow * 0.068 * GlassParams.y * darkSurface);
optical += coolIce * (bottomBounce * 0.042 * GlassParams.x * darkSurface);
optical += float3(0.92, 0.95, 1.0) * (diagSheen * 0.028 * GlassParams.y * darkSurface);
optical += lerp(coolIce, warmPlatinum, 0.38) * (spot * 0.135 * (0.42 + 0.58 * darkSurface));
optical += warmPlatinum * (ripple * 0.24);
optical += grain * (0.007 * darkSurface);

return float4(baseRGB + optical * glassMask, alpha);
"""
    custom.set_editor_property('code', hlsl.strip())

    wire(orig_emissive, orig_emissive_out, custom, 'BaseRGB')
    wire(orig_opacity, orig_opacity_out, custom, 'BaseAlpha')
    wire(uv, '', custom, 'UV')
    wire(hover_uv, 'RGBA', custom, 'HoverUV')
    wire(glass_params, 'RGBA', custom, 'GlassParams')
    wire(cam_vec, '', custom, 'CamVec')
    wire(norm_ws, '', custom, 'NormalWS')

    mask_rgb = create(u.MaterialExpressionComponentMask, 1000, 140)
    mask_rgb.set_editor_property('r', True)
    mask_rgb.set_editor_property('g', True)
    mask_rgb.set_editor_property('b', True)
    mask_rgb.set_editor_property('a', False)
    wire(custom, '', mask_rgb, '')

    mask_a = create(u.MaterialExpressionComponentMask, 1000, 300)
    mask_a.set_editor_property('r', False)
    mask_a.set_editor_property('g', False)
    mask_a.set_editor_property('b', False)
    mask_a.set_editor_property('a', True)
    wire(custom, '', mask_a, '')

    ed.connect_material_property(mask_rgb, '', u.MaterialProperty.MP_EMISSIVE_COLOR)
    ed.connect_material_property(mask_a, '', u.MaterialProperty.MP_OPACITY)
    ed.recompile_material(mat)
    assert assets.save_loaded_asset(mat, False), f'Failed to save {GLASS_PATH}'
    u.log(f'SPATIAL_GLASS_MATERIAL_OK {GLASS_PATH}')


def build_ray_beam_material():
    if assets.does_asset_exist(RAY_PATH):
        mat = assets.load_asset(RAY_PATH)
        ed.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset('M_SpatialRayBeam', ROOT, u.Material, u.MaterialFactoryNew())
    assert mat is not None, f'Failed to create {RAY_PATH}'

    mat.set_editor_property('blend_mode', u.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property('two_sided', True)

    create = lambda cls, x, y: ed.create_material_expression(mat, cls, x, y)
    uv = create(u.MaterialExpressionTextureCoordinate, -460, -100)
    cam_vec = create(u.MaterialExpressionCameraVectorWS, -460, 80)
    norm_ws = create(u.MaterialExpressionVertexNormalWS, -460, 220)
    tint = create(u.MaterialExpressionVectorParameter, -460, 360)
    tint.set_editor_property('parameter_name', 'BeamColor')
    tint.set_editor_property('default_value', u.LinearColor(0.86, 0.91, 1.0, 0.72))

    custom = create(u.MaterialExpressionCustom, -120, 60)
    custom.set_editor_property('description', 'Sleek Spatial Gradient Beam')
    custom.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT4)
    pins = []
    for name in ('UV', 'CamVec', 'NormalWS', 'BeamColor'):
        pin = u.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    custom.set_editor_property('inputs', pins)

    hlsl = r"""
float core = pow(saturate(abs(dot(normalize(NormalWS), normalize(CamVec)))), 1.45);
float fadeNear = smoothstep(0.0, 0.18, UV.y);
float fadeFar = smoothstep(1.0, 0.72, UV.y);
float alpha = core * fadeNear * fadeFar * BeamColor.a;
float3 col = BeamColor.rgb * (0.9 + 0.5 * core);
return float4(col, alpha);
"""
    custom.set_editor_property('code', hlsl.strip())
    wire(uv, '', custom, 'UV')
    wire(cam_vec, '', custom, 'CamVec')
    wire(norm_ws, '', custom, 'NormalWS')
    wire(tint, 'RGBA', custom, 'BeamColor')

    mask_rgb = create(u.MaterialExpressionComponentMask, 200, -20)
    mask_rgb.set_editor_property('r', True)
    mask_rgb.set_editor_property('g', True)
    mask_rgb.set_editor_property('b', True)
    mask_rgb.set_editor_property('a', False)
    wire(custom, '', mask_rgb, '')

    mask_a = create(u.MaterialExpressionComponentMask, 200, 120)
    mask_a.set_editor_property('r', False)
    mask_a.set_editor_property('g', False)
    mask_a.set_editor_property('b', False)
    mask_a.set_editor_property('a', True)
    wire(custom, '', mask_a, '')

    ed.connect_material_property(mask_rgb, '', u.MaterialProperty.MP_EMISSIVE_COLOR)
    ed.connect_material_property(mask_a, '', u.MaterialProperty.MP_OPACITY)
    ed.recompile_material(mat)
    assert assets.save_loaded_asset(mat, False), f'Failed to save {RAY_PATH}'
    u.log(f'SPATIAL_RAY_MATERIAL_OK {RAY_PATH}')


build_glass_panel_material()
build_ray_beam_material()
