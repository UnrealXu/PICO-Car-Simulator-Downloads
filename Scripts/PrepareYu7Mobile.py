"""Pack the source YU7 cabin textures into one mobile material without changing its PC asset."""
import io
import json
import os
from pathlib import Path
import struct

from PIL import Image, ImageDraw


CABIN = (
    'Int_DoorF', 'INT_Seat_Front', 'INT_Trunk_E', 'Int_Door_Back', 'INT_SW', 'INT_Trunk',
    'INT_Roof', 'INT_Dash', 'INT_Frame_Top', 'INT_Console', 'INT_Bottom', 'INT_Seat_Back',
)
GRID = 4
TILE = 512
PADDING = 8
INNER = TILE - 2 * PADDING
EXTENT = GRID * TILE
SCREEN_ATLAS_RECT = (400, 168, 511, 223)


def append(data, content):
    data.extend(bytes(-len(data) % 4))
    offset = len(data)
    data.extend(content)
    return offset


def add_atlas_tile(atlas, doc, data, material, x, y):
    texture_index = material['pbrMetallicRoughness']['baseColorTexture']['index']
    image_index = doc['textures'][texture_index]['source']
    view = doc['bufferViews'][doc['images'][image_index]['bufferView']]
    start = view.get('byteOffset', 0)
    with Image.open(io.BytesIO(data[start:start + view['byteLength']])) as source:
        tile = source.convert('RGBA')
    # Alpha is a local emission mask. The RGB still contains the original map.
    tile.putalpha(1)
    if material['name'] == 'INT_Dash':
        assert tile.size == (512, 512), tile.size
        mask = Image.new('L', tile.size, 1)
        ImageDraw.Draw(mask).rounded_rectangle(SCREEN_ATLAS_RECT, radius=3, fill=255)
        tile.putalpha(mask)
    tile = resize_channels(tile)
    # Replicate edge texels in the gutters for bilinear filtering and mipmaps.
    x_positions = ((0, 1, 0, PADDING), (0, INNER, PADDING, INNER), (INNER - 1, INNER, TILE - PADDING, PADDING))
    for x0, x1, dx, width in x_positions:
        for y0, y1, dy, height in x_positions:
            strip = tile.crop((x0, y0, x1, y1))
            atlas.paste(strip.resize((width, height), Image.Resampling.NEAREST), (x + dx, y + dy))


def resize_channels(tile):
    # Pillow's RGBA resize premultiplies, but the alpha here is not opacity.
    resized = tuple(channel.resize((INNER, INNER), Image.Resampling.LANCZOS) for channel in tile.split())
    return Image.merge('RGBA', resized)


def remap_uv(doc, data, index, x, y):
    source = doc['accessors'][index]
    view = doc['bufferViews'][source['bufferView']]
    assert source['componentType'] == 5126 and source['type'] == 'VEC2'
    start = source.get('byteOffset', 0) + view.get('byteOffset', 0)
    stride = view.get('byteStride', 8)
    packed = bytearray(source['count'] * 8)
    lower, upper = [1.0, 1.0], [0.0, 0.0]
    for vertex in range(source['count']):
        u, v = struct.unpack_from('<ff', data, start + vertex * stride)
        assert 0 <= u <= 1 and 0 <= v <= 1
        point = ((x + PADDING + u * INNER) / EXTENT, (y + PADDING + v * INNER) / EXTENT)
        struct.pack_into('<ff', packed, vertex * 8, *point)
        for axis, value in enumerate(point):
            lower[axis] = min(lower[axis], value)
            upper[axis] = max(upper[axis], value)
    doc['bufferViews'].append({'buffer': 0, 'byteOffset': append(data, packed), 'byteLength': len(packed)})
    doc['accessors'].append({**source, 'bufferView': len(doc['bufferViews']) - 1,
                             'byteOffset': 0, 'min': lower, 'max': upper})
    return len(doc['accessors']) - 1


def main():
    project = Path(__file__).resolve().parent.parent
    source = Path(os.environ.get('CARPROJECT_YU7_GLB',
                  project.parent / '3d-car-viewing/public/models/market/2025_xiaomi_yu7.glb'))
    target = project / 'Saved/VehicleComparison/Yu7MobileSource'
    target.mkdir(parents=True, exist_ok=True)
    glb = source.read_bytes()
    length = struct.unpack_from('<I', glb, 12)[0]
    document = json.loads(glb[20:20 + length])
    data = bytearray(glb[28 + length:])
    atlas = Image.new('RGBA', (EXTENT, EXTENT), (0, 0, 0, 0))
    materials = document['materials']
    cabin_indices = {material['name']: i for i, material in enumerate(materials) if material['name'] in CABIN}
    assert set(cabin_indices) == set(CABIN)
    atlas_slots = {}
    for i, name in enumerate(CABIN):
        x, y = (i % GRID) * TILE, (i // GRID) * TILE
        slot = cabin_indices[name]
        add_atlas_tile(atlas, document, data, materials[slot], x, y)
        atlas_slots[slot] = (x, y)
    atlas_index = cabin_indices[CABIN[0]]
    materials[atlas_index] = {'name': 'YU7_CabinAtlas', 'doubleSided': True}
    remapped = {}
    count = 0
    for mesh in document['meshes']:
        for primitive in mesh['primitives']:
            original = primitive.get('material')
            if original not in atlas_slots:
                continue
            uv = primitive['attributes']['TEXCOORD_0']
            key = (original, uv)
            if key not in remapped:
                remapped[key] = remap_uv(document, data, uv, *atlas_slots[original])
            primitive['attributes']['TEXCOORD_0'] = remapped[key]
            primitive['material'] = atlas_index
            count += 1
    atlas.save(target / 'T_YU7_CabinAtlas.png')
    data.extend(bytes(-len(data) % 4))
    document['buffers'][0]['byteLength'] = len(data)
    payload = json.dumps(document, separators=(',', ':')).encode()
    payload += b' ' * (-len(payload) % 4)
    with (target / 'YU7_Mobile.glb').open('wb') as output:
        output.write(struct.pack('<4sIIII', b'glTF', 2, 28 + len(payload) + len(data), len(payload), 0x4E4F534A))
        output.write(payload)
        output.write(struct.pack('<II', len(data), 0x004E4942))
        output.write(data)
    print(f'Packed {len(atlas_slots)} cabin materials across {count} primitives into one 2048x2048 texture')


if __name__ == '__main__':
    main()
