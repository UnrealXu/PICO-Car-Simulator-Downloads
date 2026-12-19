"""Split the optimized YU7 into a body, steering wheel and four road wheels."""
import copy
import json
from pathlib import Path
import struct


def save_group(document, data, nodes, destination):
    group = copy.deepcopy(document)
    for index, node in enumerate(group['nodes']):
        if index not in nodes:
            node.pop('mesh', None)
    group['materials'] = [{'name': material['name'], 'doubleSided': True} for material in group['materials']]
    for key in ('extensionsUsed', 'extensionsRequired', 'images', 'samplers', 'textures'):
        group.pop(key, None)
    payload = json.dumps(group, separators=(',', ':')).encode()
    payload += b' ' * (-len(payload) % 4)
    with destination.open('wb') as output:
        output.write(struct.pack('<4sIIII', b'glTF', 2, 28 + len(payload) + len(data), len(payload), 0x4E4F534A))
        output.write(payload)
        output.write(struct.pack('<II', len(data), 0x004E4942))
        output.write(data)


def main():
    folder = Path(__file__).resolve().parent.parent / 'Saved/VehicleComparison/Yu7MobileSource'
    source = (folder / 'YU7_Mobile.glb').read_bytes()
    length = struct.unpack_from('<I', source, 12)[0]
    document = json.loads(source[20:20 + length])
    data = memoryview(source)[28 + length:]
    meshes = {i: node['mesh'] for i, node in enumerate(document['nodes']) if 'mesh' in node}
    groups = {'Steering': {i for i, mesh in meshes.items()
                           if 'carInternal_SteeringWheel_Top_' in document['meshes'][mesh]['name']}}
    for name, start in (('FrontLeft', 185), ('RearLeft', 198), ('RearRight', 211), ('FrontRight', 224)):
        groups[name] = set(range(start, start + 12)) & meshes.keys()
        assert len(groups[name]) == 7 and any('carTyre' in document['meshes'][meshes[i]]['name'] for i in groups[name]), name
    assert len(groups['Steering']) == 2
    assert len(set().union(*groups.values())) == sum(map(len, groups.values()))
    groups['Body'] = set(meshes) - set().union(*groups.values())
    for name, included in groups.items():
        save_group(document, data, included, folder / f'Yu7Drive{name}.glb')
    print('YU7 drive source parts:', {name: len(group) for name, group in groups.items()})


if __name__ == '__main__':
    main()
