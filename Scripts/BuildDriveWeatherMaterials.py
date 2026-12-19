"""Build the route and glass materials in Unreal Editor.

To regenerate the water texture, run BakeWindshieldWater.py with desktop Python
first, then run this file with UnrealEditor -ExecutePythonScript.
"""
import unreal as u

assets = u.EditorAssetLibrary
edit = u.MaterialEditingLibrary
props = u.MaterialProperty
folder = '/Game/CarConfigurator/VRWeather/'
collection = assets.load_asset('/Game/UltraDynamicSky/Materials/Weather/UltraDynamicWeather_Parameters')


def node(mat, cls, x, y, **fields):
    result = edit.create_material_expression(mat, cls, x, y)
    for key, value in fields.items():
        result.set_editor_property(key, value)
    return result


def weather(mat, name, y):
    return node(mat, u.MaterialExpressionCollectionParameter, -990, y,
                collection=collection, parameter_name=name)


def shader(mat, label, code, pins, output, y):
    inputs = []
    for name in pins:
        pin = u.CustomInput()
        pin.set_editor_property('input_name', name)
        inputs.append(pin)
    result = node(mat, u.MaterialExpressionCustom, -240, y, description=label,
                  code=code, inputs=inputs, output_type=output)
    for name, (source, channel) in pins.items():
        assert edit.connect_material_expressions(source, channel, result, name)
    return result


def wired(mat, prop):
    return (edit.get_material_property_input_node(mat, prop),
            str(edit.get_material_property_input_node_output_name(mat, prop)))


def output(expr, prop):
    assert edit.connect_material_property(expr, '', prop)


def save(mat):
    edit.recompile_material(mat)
    assert assets.save_loaded_asset(mat, False)
    print('WEATHER_GRAPH_SAVED', mat.get_path_name())


def built(mat, label):
    return any(n.get_outer() == mat and n.get_editor_property('description') == label
               for n in u.ObjectIterator(u.MaterialExpressionCustom))


def road():
    mat = assets.load_asset(folder + 'M_DriveRoadSurface')
    label = 'Route snow coverage'
    if built(mat, label):
        return
    grain = next(n for n in u.ObjectIterator(u.MaterialExpressionTextureSample) if n.get_outer() == mat)
    mask = shader(mat, label, '''
        float cover = saturate(max(SnowCover, Snowfall * 0.65));
        return cover * smoothstep(-0.18, 0.58, Grain + cover * 0.32);
    ''', {'Grain': (grain, 'R'), 'SnowCover': (weather(mat, 'Snowy', 550), ''),
          'Snowfall': (weather(mat, 'Snowing', 650), '')}, u.CustomMaterialOutputType.CMOT_FLOAT1, 530)
    for prop, snow, size in [(props.MP_BASE_COLOR, 'float3(0.76, 0.84, 0.91) * (0.82 + 0.18 * Grain)', 3),
                             (props.MP_ROUGHNESS, '0.90 + 0.07 * Grain', 1)]:
        original = wired(mat, prop)
        expr = shader(mat, 'Snow on ' + prop.name, 'return lerp(Original, ' + snow + ', Coverage);',
                      {'Original': original, 'Grain': (grain, 'R'), 'Coverage': (mask, '')},
                      u.CustomMaterialOutputType.CMOT_FLOAT3 if size == 3 else u.CustomMaterialOutputType.CMOT_FLOAT1, 720)
        output(expr, prop)
    save(mat)


def glass(mat, across):
    def find(label):
        return next((n for n in u.ObjectIterator(u.MaterialExpressionCustom)
                     if n.get_outer() == mat and n.get_editor_property('description') == label), None)

    if find('Water lens screen offset'):
        return

    atlas = assets.load_asset(folder + 'T_WindshieldWater')
    env = assets.load_asset('/Game/CarConfigurator/VRCabin/T_PicoSaltFlatsReflection')
    assert atlas and env
    water = node(mat, u.MaterialExpressionTextureObject, -1000, 1040, texture=atlas,
                 sampler_type=u.MaterialSamplerType.SAMPLERTYPE_MASKS)
    old = find('Windshield rain beads')
    if old:
        pins = list(old.get_editor_property('inputs'))
        pin = u.CustomInput()
        pin.set_editor_property('input_name','Water')
        old.set_editor_property('inputs', pins+[pin])
        assert edit.connect_material_expressions(water,'',old,'Water')
        drops = old
    else:
        pos = node(mat, u.MaterialExpressionPreSkinnedPosition, -1140, 810)
        interp = node(mat, u.MaterialExpressionVertexInterpolator, -950, 810)
        assert edit.connect_material_expressions(pos, '', interp, '')
        drops = shader(mat, 'Windshield rain beads','return 0;',
                       {'Water':(water,''),'Rain':(weather(mat,'Raining',720),''),
                        'LocalPos':(interp,''),'T':(node(mat,u.MaterialExpressionTime,-990,900),'')},
                       u.CustomMaterialOutputType.CMOT_FLOAT3,810)

    drops.set_editor_property('description','Windshield water height sequence')
    drops.set_editor_property('output_type',u.CustomMaterialOutputType.CMOT_FLOAT3)
    drops.set_editor_property('code', """
        if (Rain < 0.002) return 0;
        // One tile spans 32 cm. Project height along the inclined pane into downhill distance.
        float2 cm = float2(ACROSS, -LocalPos.z * 1.95);
        float2 uv = frac(cm / 32.0);
        float frame = frac(T * 0.25 + dot(cm, float2(0.0031,0.0017))) * 64.0;
        float2 tiles = float2(floor(frame), fmod(floor(frame)+1.0,64.0));
        float2 offsets = fmod(tiles,8.0);
        float2 rows = floor(tiles/8.0);
        uv = clamp(uv,0.001,0.999);
        float3 a = Texture2DSampleLevel(Water, WaterSampler,(uv+float2(offsets.x,rows.x))/8.0,0).rgb;
        float3 b = Texture2DSampleLevel(Water, WaterSampler,(uv+float2(offsets.y,rows.y))/8.0,0).rgb;
        float3 height = lerp(a,b,frac(frame));
        float coverage = smoothstep(lerp(0.47,0.025,saturate(Rain)),0.83,height.b)
                       * saturate(Rain*3.5);
        return float3((height.rg*2.0-1.0)*coverage, coverage);
    """.replace('ACROSS',across))

    view = node(mat,u.MaterialExpressionCameraVectorWS,-870,1180)
    probe = node(mat,u.MaterialExpressionTextureObject,-860,1300,texture=env,
                 sampler_type=u.MaterialSamplerType.SAMPLERTYPE_COLOR)
    optical = shader(mat,'Water lens environment',"""
        if (Drop.z < 0.003) return 0;
        float3 incident = -normalize(ViewDir);
        float3 horizontal = normalize(cross(float3(0,0,1),incident) + float3(1e-5,0,0));
        float3 vertical = cross(incident,horizontal);
        float3 lensRay = normalize(incident + 1.9*(horizontal*Drop.x - vertical*Drop.y));
        float3 scene = TextureCubeSampleLevel(Env, EnvSampler, lensRay, 1.5).rgb;
        float sky = smoothstep(-0.14,0.14,lensRay.z);
        float skyGround = lerp(0.028,0.46,sky);
        float light = min(dot(scene,float3(0.2126,0.7152,0.0722)),1.0);
        return float3(0.75,0.86,0.97)*(skyGround*.62 + light*.21)*Drop.z;
    """,{'Drop':(drops,''),'Env':(probe,''),'ViewDir':(view,'')},u.CustomMaterialOutputType.CMOT_FLOAT3,1170)

    def mix(prop,code,extra,size):
        label = 'Wet glass '+prop.name
        expr = find(label)
        if expr:
            pins = list(expr.get_editor_property('inputs'))
            for key,(source,chan) in extra.items():
                pin=u.CustomInput()
                pin.set_editor_property('input_name',key)
                pins.append(pin)
                expr.set_editor_property('inputs',pins)
                assert edit.connect_material_expressions(source,chan,expr,key)
            expr.set_editor_property('code',code)
        else:
            source,chan=wired(mat,prop)
            if not source:
                source=node(mat,u.MaterialExpressionConstant,-630,1450,r=0.)
                chan=''
            expr=shader(mat,label,code,{'Base':(source,chan),'Drop':(drops,''),**extra},size,1400)
        output(expr,prop)

    scalar=u.CustomMaterialOutputType.CMOT_FLOAT1
    vec=u.CustomMaterialOutputType.CMOT_FLOAT3
    mix(props.MP_OPACITY,'return lerp(Base,0.37+0.30*saturate(length(Drop.xy)),Drop.z);',{},scalar)
    mix(props.MP_EMISSIVE_COLOR,'return Base + Lens;',{'Lens':(optical,'')},vec)
    # Only water-covered pixels displace the background. Leave the dry normal unwired.
    mat.set_editor_property('refraction_method',u.RefractionMode.RM_2D_OFFSET)
    offset=shader(mat,'Water lens screen offset','return float2(Drop.x,-Drop.y)*float2(0.018,0.013);',
                  {'Drop':(drops,'')},u.CustomMaterialOutputType.CMOT_FLOAT2,1480)
    output(offset,props.MP_REFRACTION)
    save(mat)


def add_sweep(mat, yu7, motion):
    from pathlib import Path
    custom = {n.get_editor_property('description'): n for n in u.ObjectIterator(u.MaterialExpressionCustom)
              if n.get_outer() == mat}
    drops = custom['Windshield water height sequence']
    def connect(target, key, source):
        pins = list(target.get_editor_property('inputs'))
        if not any(str(pin.get_editor_property('input_name')) == key for pin in pins):
            pin = u.CustomInput()
            pin.set_editor_property('input_name', key)
            target.set_editor_property('inputs', pins + [pin])
        assert edit.connect_material_expressions(source, '', target, key)
    effect = custom.get('Automatic windshield sweep')
    if not effect:
        pos = node(mat,u.MaterialExpressionPreSkinnedPosition,-1600,1700)
        local = node(mat,u.MaterialExpressionVertexInterpolator,-1350,1700)
        assert edit.connect_material_expressions(pos,'',local,'')
        def param(key):
            return node(mat,u.MaterialExpressionCollectionParameter,-1300,1800,
                        collection=motion,parameter_name=key)
        effect = shader(mat,'Automatic windshield sweep','return 0;',
                        {'P':(local,''),'Motion':(param('Sweep'),''),'Weather':(param('GlassWeather'),'')},
                        u.CustomMaterialOutputType.CMOT_FLOAT4,1800)
    setup = ('float3 n=cross(ddx(P),ddy(P)); bool Front=P.y>12 && abs(n.y)>0.39*length(n); float Width=82; float2 Pane=float2(P.x,(P.z-101)*2.06);'
             if yu7 else 'bool Front=true; float Width=73; float2 Pane=float2(P.y,(P.z-59.0)*2.05);')
    effect.set_editor_property('code',setup+"\n"+Path(__file__).with_name('WindshieldSweep.hlsl').read_text(encoding='utf-8-sig'))
    connect(drops,'SweepFX',effect)
    # Rain on side windows retains its original behavior.
    drops.set_editor_property('code',drops.get_editor_property('code').replace(
        'return float3((height.rg*2.0-1.0)*coverage, coverage);',
        'return float3((height.rg*2.0-1.0)*coverage, coverage)*SweepFX.x;'))
    for key,code in {
        'Wet glass MP_OPACITY':'float wet=lerp(Base,0.37+0.30*saturate(length(Drop.xy)),Drop.z); return lerp(lerp(wet,.98,SweepFX.y),1,SweepFX.z);',
        'Wet glass MP_EMISSIVE_COLOR':'float3 wet=Base+Lens; float3 frost=float3(.49,.56,.65); return lerp(lerp(wet,frost,SweepFX.y),float3(.006,.008,.011)+SweepFX.w*.038,SweepFX.z);'
    }.items():
        connect(custom[key],'SweepFX',effect)
        custom[key].set_editor_property('code',code)
    # Override transmitted glass color on the opaque rubber and snow as well.
    if not yu7:
        dark = custom.get('Blade and slush surface')
        if not dark:
            base, chan = wired(mat,props.MP_BASE_COLOR)
            if base:
                dark = shader(mat,'Blade and slush surface',
                              'return lerp(lerp(Base,float3(.55,.61,.67),FX.y),float3(.008,.009,.012),FX.z);',
                              {'Base':(base,chan),'FX':(effect,'')},u.CustomMaterialOutputType.CMOT_FLOAT3,2050)
                output(dark,props.MP_BASE_COLOR)
    save(mat)


def motion_collection():
    path=folder+'MPC_WindshieldMotion'
    if assets.does_asset_exist(path): return assets.load_asset(path)
    motion=u.AssetToolsHelpers.get_asset_tools().create_asset('MPC_WindshieldMotion',folder.rstrip('/'),
            u.MaterialParameterCollection,u.MaterialParameterCollectionFactoryNew())
    entries=[]
    for key,initial in [('Sweep',(-1,1,1000,0)),('GlassWeather',(0,0,0,0))]:
        entry=u.CollectionVectorParameter()
        entry.set_editor_property('parameter_name',key)
        entry.set_editor_property('default_value',u.LinearColor(*initial))
        entries.append(entry)
    motion.set_editor_property('vector_parameters',entries)
    assert assets.save_loaded_asset(motion,False)
    return motion


def import_water():
    from pathlib import Path
    project = Path(__file__).resolve().parents[1]
    source = project / 'Saved/WindshieldWater/T_WindshieldWater.png'
    package = project / 'Content/CarConfigurator/VRWeather/T_WindshieldWater.uasset'
    if package.exists() and (not source.exists() or package.stat().st_mtime >= source.stat().st_mtime):
        return
    assert source.exists(), 'Run Scripts/BakeWindshieldWater.py before importing the water texture'
    task=u.AssetImportTask()
    task.set_editor_property('filename',str(source))
    task.set_editor_property('destination_path',folder.rstrip('/'))
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated',True)
    task.set_editor_property('save',True)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex=assets.load_asset(folder+'T_WindshieldWater')
    tex.set_editor_property('srgb',False)
    tex.set_editor_property('compression_settings',u.TextureCompressionSettings.TC_MASKS)
    tex.set_editor_property('mip_gen_settings',u.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    tex.set_editor_property('never_stream',True)
    assert assets.save_loaded_asset(tex,False)


import_water()

road()
inner = assets.load_asset('/Game/References/AutomotiveMats/Materials/Exterior/Glass/MI_Glass_Windshield_Int')
path = folder + 'M_WindshieldWeather'
master = assets.load_asset(path) if assets.does_asset_exist(path) else assets.duplicate_asset(inner.get_editor_property('parent').get_path_name().split('.')[0], path)
glass(master, 'LocalPos.y')
if inner.get_editor_property('parent') != master:
    edit.set_material_instance_parent(inner, master)
    assert assets.save_loaded_asset(inner, False)
yu7 = assets.load_asset('/Game/CarConfigurator/VehicleComparison/YU7/Mobile/M_Yu7MobileWindows')
glass(yu7, 'LocalPos.x')
motion = motion_collection()
add_sweep(master,False,motion)
add_sweep(yu7,True,motion)
print('WEATHER_MATERIALS_READY')
