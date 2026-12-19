"""Build the Android cabin variants from the authored automotive materials."""
import unreal as u

ROOT = '/Game/CarConfigurator/VRCabin'
AUTOMOTIVE = '/Game/References/AutomotiveMats'
MASTER = ROOT + '/M_CabinOpaque'
BASE_MASTER = AUTOMOTIVE + '/Masters/M_Opaque_Master'
ed = u.MaterialEditingLibrary
assets = u.EditorAssetLibrary

# Keep the parameter overrides, textures and static switches of each original instance.
instances = (
    'Exterior/Metal/MI_Metal_Chrome_02',
    'Exterior/Metal/MI_Metal_Chrome_01',
    'Exterior/Metal/MI_Metal_Frosted_Int',
    'Exterior/Metal/MI_Miror',
    'Exterior/Plastic/MI_Plastic_Clean',
    'Exterior/Plastic/MI_Plastic_Glossy',
    'Exterior/Plastic/MI_Plastic_Glossy_Infotainment',
    'Exterior/Plastic/MI_Plastic_Satin',
    'Exterior/Rubber/MI_Rubber_Rough',
    'Interior/Metal/MI_Metal_Steel_SandBlast',
    'Interior/Plastic/MI_Plastic_Smooth',
    'Interior/Plastic/MI_Plastic_Smooth_Dark',
    'Interior/Plastic/MI_Plastic_Smooth_Brown',
    'Interior/Plastic/MI_Plastic_SmallGrain_Grey',
    'Interior/Plastic/MI_Plastic_SmallGrain_White',
    'Interior/Plastic/MI_Plastic_Leather_Black',
    'Interior/Plastic/MI_Plastic_Polyviny_Carbonate',
    'Interior/Wood/MI_Wood_Oak_Veneer_01',
    'Interior/Wood/MI_Wood_Oak_Veneer_03',
    'Interior/CarbonFiber/MI_CarbonFiber',
    'Interior/Leather/MI_Leather_Brown',
    'Interior/Leather/MI_Leather_Brown_Perforated',
    'Interior/Leather/MI_Leather_Black',
    'Interior/Leather/MI_Leather_Black_Perforated',
    'Interior/Leather/MI_Leather_Black_PerforatedSeats',
    'Interior/Leather/MI_Leather_Smooth_Black',
    'Interior/Leather/MI_Leather_Grey',
    'Interior/Leather/MI_Leather_Grey_Perforated',
    'Interior/Leather/MI_Leather_Beige',
    'Interior/Leather/MI_Leather_Beige_Perforated',
)

def copy_asset(source, target):
    obj = assets.load_asset(target) if assets.does_asset_exist(target) else assets.duplicate_asset(source, target)
    if obj is None:
        raise RuntimeError(target)
    return obj

m = copy_asset(BASE_MASTER, MASTER)
pose_path = ROOT + '/MPC_PicoCabinPose'
pose_collection = assets.load_asset(pose_path) if assets.does_asset_exist(pose_path) else None
if not pose_collection:
    pose_collection = u.AssetToolsHelpers.get_asset_tools().create_asset(
        'MPC_PicoCabinPose', ROOT, u.MaterialParameterCollection, u.MaterialParameterCollectionFactoryNew())
    entries = []
    for name, default in (('CabinOrigin', (0, 0, 30.5, 0)), ('CabinForward', (0, 1, 0, 0))):
        entry = u.CollectionVectorParameter()
        entry.set_editor_property('parameter_name', name)
        entry.set_editor_property('default_value', u.LinearColor(*default))
        entries.append(entry)
    pose_collection.set_editor_property('vector_parameters', entries)
    assert assets.save_loaded_asset(pose_collection, False)
property_id = u.MaterialProperty.MP_MATERIAL_ATTRIBUTES
if not isinstance(ed.get_material_property_input_node(m, property_id), u.MaterialExpressionMakeMaterialAttributes):
    original = u.find_object(m, 'MaterialExpressionMaterialFunctionCall_1')
    assert original
    create = lambda kind, x, y: ed.create_material_expression(m, kind, x, y)

    def wire(src, output, dst, inp):
        if not ed.connect_material_expressions(src, output, dst, inp):
            raise RuntimeError(f'Cannot wire {src.get_name()}.{output} to {dst.get_name()}.{inp}')

    source = create(u.MaterialExpressionBreakMaterialAttributes, 300, 0)
    destination = create(u.MaterialExpressionMakeMaterialAttributes, 1010, 0)
    wire(original,'Result',source,'Attr')
    for channel in ('Metallic','Specular','Roughness','Anisotropy','Normal','Tangent',
                    'AmbientOcclusion','ClearCoat','ClearCoatRoughness'):
        wire(source,channel,destination,channel)
    shader = create(u.MaterialExpressionCustom,710,20)
    shader.set_editor_property('description','Windshield daylight and cabin reflections')
    shader.set_editor_property('output_type',u.CustomMaterialOutputType.CMOT_FLOAT3)
    color_out = u.CustomOutput()
    color_out.set_editor_property('output_name','TintedBase')
    color_out.set_editor_property('output_type',u.CustomMaterialOutputType.CMOT_FLOAT3)
    shader.set_editor_property('additional_outputs',[color_out])
    inputs = ('Base','OldEmissive','Roughness','SurfacePosition','Eye','Normal','CabinOrigin','CabinSide','CabinForward','Daylight','Screen')
    pins=[]
    for name in inputs:
        v=u.CustomInput()
        v.set_editor_property('input_name',name)
        pins.append(v)
    shader.set_editor_property('inputs',pins)
    for output, name in [('BaseColor','Base'),('EmissiveColor','OldEmissive'),('Roughness','Roughness')]:
        wire(source,output,shader,name)
    world = create(u.MaterialExpressionWorldPosition,260,340)
    # The default World Position output is absolute, with world-position offsets.
    wire(world,'',shader,'SurfacePosition')
    wire(create(u.MaterialExpressionCameraVectorWS,260,470),'',shader,'Eye')
    wire(create(u.MaterialExpressionPixelNormalWS,260,580),'',shader,'Normal')
    for i,(name,value) in enumerate((('CabinOrigin',(0,0,30.5)),('CabinSide',(1,0,0)),('CabinForward',(0,1,0)))):
        node=create(u.MaterialExpressionVectorParameter,160,680+120*i)
        node.set_editor_property('parameter_name',name)
        node.set_editor_property('default_value',u.LinearColor(*value,1.0))
        wire(node,'RGB',shader,name)
    for i,(name,value) in enumerate((('Daylight',1.0),('Screen',0.0))):
        node=create(u.MaterialExpressionScalarParameter,510,740+120*i)
        node.set_editor_property('parameter_name',name)
        node.set_editor_property('default_value',value)
        wire(node,'',shader,name)
    wire(shader,'TintedBase',destination,'BaseColor')
    wire(shader,'',destination,'EmissiveColor')
    assert ed.connect_material_property(destination,'',property_id)
else:
    shader = next(node for node in u.ObjectIterator(u.MaterialExpressionCustom)
                  if node.get_outer() == m and node.get_editor_property('description') == 'Windshield daylight and cabin reflections')
shader.set_editor_property('inputs', [pin for pin in shader.get_editor_property('inputs')
                                      if str(pin.get_editor_property('input_name')) != 'CabinSide'])
for name, y in (('CabinOrigin', 680), ('CabinForward', 800)):
    source = next((node for node in u.ObjectIterator(u.MaterialExpressionCollectionParameter)
                   if node.get_outer() == m and str(node.get_editor_property('parameter_name')) == name), None)
    if not source:
        source = ed.create_material_expression(m, u.MaterialExpressionCollectionParameter, 160, y)
        source.set_editor_property('collection', pose_collection)
        source.set_editor_property('parameter_name', name)
    assert ed.connect_material_expressions(source, '', shader, name), name
mirror = next((pin for pin in shader.get_editor_property('inputs')
               if str(pin.get_editor_property('input_name')) == 'Mirror'), None)
if not mirror:
    mirror = u.CustomInput()
    mirror.set_editor_property('input_name', 'Mirror')
    shader.set_editor_property('inputs', list(shader.get_editor_property('inputs')) + [mirror])
    mirror_parameter = ed.create_material_expression(m, u.MaterialExpressionScalarParameter, 510, 970)
    mirror_parameter.set_editor_property('parameter_name', 'Mirror')
    assert ed.connect_material_expressions(mirror_parameter, '', shader, 'Mirror')
shader.set_editor_property('code', """
    // The aperture is expressed in vehicle space, so both eyes see the same shadow.
    float3 local = SurfacePosition - CabinOrigin.xyz;
    float2 nose = CabinForward.xy;
    float side = dot(local.xy, float2(nose.y, -nose.x));
    float forward = dot(local.xy, nose);
    float top = smoothstep(44.0, 59.0, local.z);
    float aperture = smoothstep(-63.0, -55.0, side + 0.34 * (forward + 76.0));
    float windscreen = top * aperture * smoothstep(-139.0, -95.0, forward) * smoothstep(0.04, 0.58, Normal.z);
    float daytime = saturate(Daylight);
    float morningFacing = saturate(dot(nose, float2(-0.25, 0.866)));
    float sun = windscreen * daytime * lerp(0.68, 1.0, morningFacing);
    float3 shadowTint = lerp(float3(0.55, 0.61, 0.73), float3(0.69, 0.75, 0.86), daytime);
    float3 keyTint = float3(1.10, 1.01, 0.92);
    float3 lit = Base * lerp(shadowTint, keyTint, sun);

    // A broad sky reflection follows the view. Less rough surfaces retain a narrower highlight.
    float3 refl = reflect(-Eye, Normal);
    float fresnel = 1.0 - saturate(dot(Eye, Normal));
    float strip = smoothstep(0.12, 0.94, refl.z) * (0.23 + 0.77 * fresnel * fresnel);
    float gloss = 1.0 - saturate(Roughness);
    float3 sky = float3(0.06, 0.095, 0.17) * (0.24 + 0.76 * daytime);
    float cabinBounce = lerp(0.14, 0.30, smoothstep(-24.0, 110.0, local.z))
        * lerp(0.75, 1.0, saturate(0.5 + Normal.z));
    float3 baked = Base * (float3(0.034, 0.047, 0.071) + cabinBounce * float3(0.91, 0.95, 1.0));
    float materialLight = 0.34 + 0.66 * saturate(dot(Base, float3(0.23, 0.63, 0.14)) * 10.0);
    baked += sun * materialLight * float3(0.19, 0.155, 0.128);
    baked += sky * strip * gloss * gloss * (0.26 + 0.45 * sun);
    float screenBlend = saturate(Screen);
    TintedBase = lerp(lit, float3(0.003, 0.004, 0.009), screenBlend);
    float horizon = smoothstep(-0.2, 0.26, refl.z);
    float3 mirrorEnvironment = lerp(float3(0.073, 0.079, 0.081), float3(0.081, 0.119, 0.156), horizon);
    mirrorEnvironment *= lerp(0.70, 1.0, daytime);
    return OldEmissive + lerp(lerp(baked, sky * (0.038 + 0.20 * strip), screenBlend), mirrorEnvironment, saturate(Mirror));
    """)
ed.recompile_material(m)
assert assets.save_loaded_asset(m,False)
for path in instances:
    name=path.rsplit('/',1)[-1]
    new=copy_asset(AUTOMOTIVE+'/Materials/'+path,ROOT+'/'+name)
    ed.set_material_instance_parent(new,m)
    if name.endswith('Glossy_Infotainment'):
        ed.set_material_instance_scalar_parameter_value(new,'Screen',1.0)
        ed.set_material_instance_scalar_parameter_value(new,'Roughness Min',0.22)
        ed.set_material_instance_scalar_parameter_value(new,'Roughness Max',0.34)
    if name == 'MI_Miror':
        ed.set_material_instance_scalar_parameter_value(new, 'Mirror', 1.0)
    ed.update_material_instance(new)
    assert assets.save_loaded_asset(new,False)
print('CABIN21_BUILT',len(instances))
