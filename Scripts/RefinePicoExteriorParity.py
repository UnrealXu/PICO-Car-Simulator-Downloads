"""Tune the mobile weather branches and prepare the wheel and lamp materials."""

import unreal as u

assets = u.EditorAssetLibrary
editor = u.MaterialEditingLibrary
props = u.MaterialProperty
folder = "/Game/CarConfigurator/VRWeather"


def shader(material, description):
    return next(node for node in u.ObjectIterator(u.MaterialExpressionCustom)
                if node.get_outer() == material and node.get_editor_property("description") == description)


def save(material):
    editor.recompile_material(material)
    assert assets.save_loaded_asset(material, False), material.get_path_name()
    u.log("PICO_PARITY_SAVED " + material.get_path_name())


surface = "/Game/CarConfigurator/Configurator/Art/SaltFlats/Surface/"
for name in ("M_IH_Floor", "M_IH_FloorCracks"):
    material = assets.load_asset(surface + name)
    shader(material, "Mobile wet, snow and dust color").set_editor_property("code", """
        float3 soaked = lerp(Original * 0.68, float3(0.13, 0.15, 0.19), 0.58);
        float3 wetBase = lerp(Original, soaked, saturate(Wet));
        float3 dusty = lerp(wetBase, float3(0.45,0.29,0.16), Dust * 0.48);
        float3 snow = lerp(float3(0.71,0.77,0.86), saturate(Original * 1.33), 0.10);
        return lerp(dusty, snow, Cover);
    """)
    shader(material, "Mobile weather roughness").set_editor_property("code", """
        return lerp(lerp(Original, 0.43, saturate(Wet)), 0.81, Cover);
    """)
    save(material)

paint = assets.load_asset("/Game/References/AutomotiveMats/Masters/M_CarPaint_Master")
shader(paint, "Mobile weather roughness").set_editor_property("code", """
    return lerp(lerp(Original, max(Original, 0.29), saturate(Wet)), 0.81, Cover);
""")
save(paint)


def get_material(name):
    path = f"{folder}/{name}"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    return u.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, u.Material, u.MaterialFactoryNew())


def expression(material, input_property, node_class, y, value_property=None, value=None):
    node = editor.get_material_property_input_node(material, input_property)
    if node is None:
        node = editor.create_material_expression(material, node_class, -300, y)
        assert editor.connect_material_property(node, "", input_property)
    if value_property:
        node.set_editor_property(value_property, value)
    return node


wheel = get_material("M_PicoWheelAlloy")
assert wheel
base = expression(wheel, props.MP_BASE_COLOR, u.MaterialExpressionVectorParameter, 0)
base.set_editor_property("parameter_name", "Alloy Tint")
base.set_editor_property("default_value", u.LinearColor(0.41, 0.43, 0.46, 1))
expression(wheel, props.MP_METALLIC, u.MaterialExpressionConstant, 140, "r", 0.32)
expression(wheel, props.MP_ROUGHNESS, u.MaterialExpressionConstant, 260, "r", 0.38)
expression(wheel, props.MP_EMISSIVE_COLOR, u.MaterialExpressionConstant3Vector, 380,
           "constant", u.LinearColor(0.055, 0.06, 0.068, 1))
save(wheel)

glow = get_material("M_PicoHeadlightGlow")
assert glow
glow.set_editor_property("blend_mode", u.BlendMode.BLEND_ADDITIVE)
glow.set_editor_property("shading_model", u.MaterialShadingModel.MSM_UNLIT)
glow.set_editor_property("two_sided", True)
shape = expression(glow, props.MP_EMISSIVE_COLOR, u.MaterialExpressionCustom, 0)
shape.set_editor_property("output_type", u.CustomMaterialOutputType.CMOT_FLOAT3)
shape.set_editor_property("code", """
    float r = length(uv * 2.0 - 1.0);
    float core = 1.0 - smoothstep(0.06, 0.40, r);
    float halo = 1.0 - smoothstep(0.15, 1.0, r);
    return float3(0.86, 0.94, 1.0) * (core * 1.20 + halo * halo * 0.60);
""")
if [str(pin.get_editor_property("input_name")) for pin in shape.get_editor_property("inputs")] != ["uv"]:
    pin = u.CustomInput()
    pin.set_editor_property("input_name", "uv")
    shape.set_editor_property("inputs", [pin])
uv = next((node for node in u.ObjectIterator(u.MaterialExpressionTextureCoordinate)
           if node.get_outer() == glow), None)
if uv is None:
    uv = editor.create_material_expression(glow, u.MaterialExpressionTextureCoordinate, -550, 0)
assert editor.connect_material_expressions(uv, "", shape, "uv")
save(glow)
