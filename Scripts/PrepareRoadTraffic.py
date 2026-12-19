"""Build the lightweight oncoming traffic mesh from the project's existing SUV exterior."""
import argparse
import json
from pathlib import Path
import struct

import fast_simplification
import numpy as np


def surface(name, material):
    name = name.lower()
    if any(word in name for word in ('logo', 'xiaomi', 'caliper', 'brakedisc', 'internal', 'bonnetnet')):
        return None
    if material == 'CarPaint':
        return 'Paint', .16
    if material in ('Windows', 'D_Glass'):
        return 'Glass', .19
    if material == 'Light_Glass':
        return ('RearLamp' if 'back' in name else 'Headlamp'), .16
    if material in ('tyre_3', 'Yu7RIM_C1', 'RIM_C2'):
        return ('Trim' if material == 'Yu7RIM_C1' else 'Dark'), .12
    if material in ('Black_Mat', 'Plastic_SH', 'Blaack_Paint', 'dark_Gray_Map', 'Mirrors', 'LIGHT_PLASTIC_SH'):
        return 'Dark', .065
    return None


def build(source, destination):
    raw = source.read_bytes()
    json_size = struct.unpack_from('<I', raw, 12)[0]
    source = json.loads(raw[20:20 + json_size])
    data = memoryview(raw)[28 + json_size:]
    shapes = {}

    def accessor(index, width):
        desc = source['accessors'][index]
        view = source['bufferViews'][desc['bufferView']]
        dtype = {5126: '<f4', 5125: '<u4', 5123: '<u2', 5121: 'u1'}[desc['componentType']]
        return np.ndarray((desc['count'], width), dtype=dtype, buffer=data,
                          offset=view.get('byteOffset', 0) + desc.get('byteOffset', 0),
                          strides=(view.get('byteStride', np.dtype(dtype).itemsize * width), np.dtype(dtype).itemsize))

    def visit(index, parent):
        node = source['nodes'][index]
        assert not {'translation', 'rotation', 'scale'}.intersection(node)
        matrix = parent @ np.array(node.get('matrix', np.eye(4))).reshape(4, 4).T
        if 'mesh' in node:
            for primitive in source['meshes'][node['mesh']]['primitives']:
                key = surface(node['name'], source['materials'][primitive['material']]['name'])
                if not key:
                    continue
                material, ratio = key
                points = accessor(primitive['attributes']['POSITION'], 3).astype(np.float64)
                triangles = accessor(primitive['indices'], 1).reshape(-1, 3).astype(np.int32)
                if len(triangles) > 60:
                    points, triangles = fast_simplification.simplify(points, triangles,
                                                                   target_count=max(36, int(ratio * len(triangles))))
                world = (points @ matrix[:3, :3].T + matrix[:3, 3]) * 105.5
                if np.linalg.det(matrix[:3, :3]) < 0:
                    triangles = triangles[:, [0, 2, 1]]
                if len(triangles):
                    shapes.setdefault(material, []).append((world, triangles))
        for child in node.get('children', ()):
            visit(child, matrix)

    for root in source['scenes'][source.get('scene', 0)]['nodes']:
        visit(root, np.eye(4))
    floor = min(points[:, 1].min() for group in shapes.values() for points, _ in group)
    payload = bytearray()
    doc = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}],
           'nodes': [{'name': 'RoadTraffic', 'mesh': 0}], 'meshes': [{'primitives': []}],
           'materials': [], 'accessors': [], 'bufferViews': []}

    def pack(array, component, kind):
        payload.extend(bytes(-len(payload) % 4))
        raw = array.tobytes()
        view = {'buffer': 0, 'byteOffset': len(payload), 'byteLength': len(raw)}
        payload.extend(raw)
        access = {'bufferView': len(doc['bufferViews']), 'componentType': component,
                  'count': len(array), 'type': kind, 'min': np.atleast_1d(array.min(axis=0)).tolist(),
                  'max': np.atleast_1d(array.max(axis=0)).tolist()}
        doc['bufferViews'].append(view)
        doc['accessors'].append(access)
        return len(doc['accessors']) - 1

    count = 0
    for material, pieces in shapes.items():
        indices = []
        offset = 0
        for points, triangles in pieces:
            indices.append(triangles + offset)
            offset += len(points)
        points = np.concatenate([part[0] for part in pieces]).astype('<f4')
        points[:, 1] -= floor
        faces = np.concatenate(indices)
        face_normals = np.cross(points[faces[:, 1]] - points[faces[:, 0]], points[faces[:, 2]] - points[faces[:, 0]])
        normals = np.zeros_like(points)
        for corner in range(3):
            np.add.at(normals, faces[:, corner], face_normals)
        normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-8)
        doc['meshes'][0]['primitives'].append({'material': len(doc['materials']),
            'attributes': {'POSITION': pack(points, 5126, 'VEC3'), 'NORMAL': pack(normals, 5126, 'VEC3')},
            'indices': pack(faces.reshape(-1).astype('<u4'), 5125, 'SCALAR')})
        doc['materials'].append({'name': material})
        count += len(faces)
    doc['buffers'] = [{'byteLength': len(payload)}]
    metadata = json.dumps(doc, separators=(',', ':')).encode()
    metadata += b' ' * (-len(metadata) % 4)
    destination.write_bytes(struct.pack('<4sII', b'glTF', 2, 28 + len(metadata) + len(payload)) +
                            struct.pack('<I4s', len(metadata), b'JSON') + metadata +
                            struct.pack('<I4s', len(payload), b'BIN\0') + payload)
    print(f'Traffic mesh {count} triangles, {len(shapes)} materials')


if __name__ == '__main__':
    args = argparse.ArgumentParser()
    args.add_argument('source', type=Path)
    args.add_argument('destination', type=Path)
    files = args.parse_args()
    build(files.source, files.destination)
