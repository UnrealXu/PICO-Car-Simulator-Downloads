"""Author sealed, lightweight traffic meshes. Coordinates are glTF metres, +Z forward."""
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import struct


def subtract(a, b):
    return tuple(x - y for x, y in zip(a, b))


def cross(a, b):
    x, y, z = a
    u, v, w = b
    return y * w - z * v, z * u - x * w, x * v - y * u


def unit(v):
    length = math.sqrt(sum(value * value for value in v))
    return tuple(value / length for value in v)


class Mesh:
    def __init__(self):
        self.groups = defaultdict(lambda: ([], [], [], []))

    def face(self, vertices, material):
        points, normals, uv, indices = self.groups[material]
        direction = unit(subtract(vertices[1], vertices[0]))
        normal = unit(cross(direction, subtract(vertices[2], vertices[0])))
        up = cross(normal, direction)
        start = len(points)
        for point in vertices:
            local = subtract(point, vertices[0])
            points.append(point)
            normals.append(normal)
            uv.append(tuple(sum(a * b for a, b in zip(local, axis)) for axis in (direction, up)))
        for n in range(1, len(vertices) - 1):
            indices.extend((start, start + n, start + n + 1))

    def loft(self, rings, material):
        self.face(rings[0][::-1], material)
        for before, after in zip(rings, rings[1:]):
            for n in range(len(before)):
                next_n = (n + 1) % len(before)
                # Triangulate explicitly where a changing section makes a quad non-planar.
                self.face((before[n], before[next_n], after[next_n]), material)
                self.face((before[n], after[next_n], after[n]), material)
        self.face(rings[-1], material)

    def box(self, x, y, z, width, height, length, material, edge=.025):
        half_x, half_y, half_z = (width / 2, height / 2, length / 2)
        bevel = min(edge, half_x * .4, half_y * .4, half_z * .4)
        rings = []
        for dz, inset in ((-half_z, bevel), (-half_z + bevel, 0), (half_z - bevel, 0), (half_z, bevel)):
            a, b = half_x - inset, half_y - inset
            c = min(bevel, a * .5, b * .5)
            outline = ((-a+c, -b), (a-c, -b), (a, -b+c), (a, b-c), (a-c, b), (-a+c, b), (-a, b-c), (-a, -b+c))
            rings.append([(x+u, y+v, z+dz) for u,v in outline])
        self.loft(rings, material)

    def cylinder_x(self, x, y, z, bands, material, sides=24):
        rings = [[(x + offset, y + radius * math.cos(a * math.tau / sides), z + radius * math.sin(a * math.tau / sides))
                  for a in range(sides)] for offset, radius in bands]
        self.loft(rings, material)

    def write(self, path):
        payload, views, accessors, materials, primitives = bytearray(), [], [], [], []

        def pack(data, width, component, kind, target, limits=False):
            payload.extend(bytes(-len(payload) % 4))
            start = len(payload)
            template = '<' + ('I' if component == 5125 else 'f') * width
            for value in data:
                payload.extend(struct.pack(template, *(value if width > 1 else (value,))))
            views.append(dict(buffer=0, byteOffset=start, byteLength=len(payload) - start, target=target))
            item = dict(bufferView=len(views)-1, componentType=component, count=len(data), type=kind)
            if limits:
                item.update(min=[min(axis) for axis in zip(*data)], max=[max(axis) for axis in zip(*data)])
            accessors.append(item)
            return len(accessors)-1

        for name, (points, normals, uv, indices) in self.groups.items():
            attributes = dict(POSITION=pack(points, 3, 5126, 'VEC3', 34962, True),
                              NORMAL=pack(normals, 3, 5126, 'VEC3', 34962),
                              TEXCOORD_0=pack(uv, 2, 5126, 'VEC2', 34962))
            primitives.append(dict(attributes=attributes, indices=pack(indices, 1, 5125, 'SCALAR', 34963), material=len(materials)))
            materials.append(dict(name=name))
        doc = dict(asset=dict(version='2.0'), scene=0, scenes=[dict(nodes=[0])], nodes=[dict(name=path.stem, mesh=0)],
                   meshes=[dict(primitives=primitives)], materials=materials, accessors=accessors, bufferViews=views,
                   buffers=[dict(byteLength=len(payload))])
        metadata = json.dumps(doc, separators=(',', ':')).encode()
        metadata += b' ' * (-len(metadata) % 4)
        path.write_bytes(struct.pack('<4sII', b'glTF', 2, 28 + len(metadata) + len(payload)) +
                         struct.pack('<I4s', len(metadata), b'JSON') + metadata +
                         struct.pack('<I4s', len(payload), b'BIN\0') + payload)
        print(path.stem, sum(len(part[3]) // 3 for part in self.groups.values()), 'triangles')


def body(mesh, sections, axles, radius, bottom, side_sill):
    # Densify only the wheel openings. The low chassis narrows between the wheels.
    stations = set(z for z, *_ in sections)
    for axle in axles:
        stations.update(axle + (radius + .06) * n / 6 for n in range(-6, 7))
    lower, upper = sections[0][0], sections[-1][0]
    rings = []
    for z in sorted(x for x in stations if lower <= x <= upper):
        a, b = next((a, b) for a, b in zip(sections, sections[1:]) if a[0] <= z <= b[0])
        weight = (z - a[0]) / (b[0] - a[0])
        width, shoulder, top = [x + (y-x) * weight for x, y in zip(a[1:], b[1:])]
        cutout = max((radius + math.sqrt(max(0, (radius + .045) ** 2 - (z-axle) ** 2))
                      for axle in axles if abs(z-axle) < radius+.045), default=side_sill)
        sill = min(shoulder - .095, max(side_sill, cutout))
        points = ((-.58, bottom), (.58, bottom), (.92, sill), (1, sill+.055), (1, shoulder-.032),
                  (.94, shoulder+.02), (.74, top), (-.74, top), (-.94, shoulder+.02), (-1, shoulder-.032),
                  (-1, sill+.055), (-.92, sill))
        rings.append([(width*x, y, z) for x, y in points])
    mesh.loft(rings, 'Paint')


def cabin(mesh, sections, material):
    rings = []
    for z, width, bottom, roof, crown in sections:
        bevel = min((roof - bottom) * .24, .055)
        outline = ((-width*.91,bottom), (width*.91,bottom), (width,bottom+bevel),
                   (width*crown,roof-bevel*.65), (width*crown*.89,roof), (-width*crown*.89,roof),
                   (-width*crown,roof-bevel*.65), (-width,bottom+bevel))
        rings.append([(x, y, z) for x,y in outline])
    mesh.loft(rings, material)


def wheels(mesh, axles, track, radius, half_tread):
    for axle in axles:
        for side in (-1, 1):
            center = side * track / 2
            bands = [(-1, .89), (-.84, .98), (-.58, 1), (.58, 1), (.84, .98), (1, .89)]
            mesh.cylinder_x(center, radius, axle, [(x*half_tread, r*radius) for x,r in bands], 'Dark')
            hub = center + side * (half_tread+.009)
            mesh.cylinder_x(hub, radius, axle, [(-.026, .61*radius), (.026, .61*radius)], 'Trim', 20)
            face = hub + side*.03
            mesh.cylinder_x(face, radius, axle, [(-.015, .43*radius), (.015, .43*radius)], 'Dark', 20)
            mesh.cylinder_x(face+side*.017, radius, axle, [(-.014, .22*radius), (.014, .22*radius)], 'Trim', 12)
            for spoke in range(5):
                a = spoke * math.tau / 5
                outline = [(face+side*.017, radius+r*radius*math.cos(a+b), axle+r*radius*math.sin(a+b))
                           for r,b in ((.19,-.17),(.58,-.095),(.58,.095),(.19,.17))]
                mesh.face(outline if side > 0 else outline[::-1], 'Trim')


def front_and_rear(mesh, front, rear, y, track, lamp_width, lamp_height, grille):
    for side in (-1, 1):
        mesh.box(side*track, y, front-.037, lamp_width, lamp_height, .14, 'Headlamp')
        mesh.box(side*track, y, rear+.035, lamp_width*.88, lamp_height*.88, .14, 'RearLamp')
    mesh.box(0, y-.18, front-.016, grille, .18, .09, 'Dark')
    for dy in (-.23,-.18,-.13):
        mesh.box(0,y+dy,front+.031,grille*.91,.013,.02,'Trim',.006)
    mesh.box(0,y-.19,rear-.03,.33,.105,.04,'Trim',.009)


def mirrors(mesh, x, y, z):
    for side in (-1,1):
        mesh.box(side*x, y-.046, z, .23, .047, .11, 'Dark')
        mesh.box(side*(x+.055), y, z, .22, .135, .21, 'Paint', .047)
        mesh.box(side*(x+.055),y,z-.096,.155,.084,.023,'Glass',.012)


def sedan():
    mesh = Mesh()
    axles = (-1.39, 1.36)
    body(mesh, [(-2.32,.77,.71,.76),(-2.17,.87,.80,.89),(-1.61,.92,.85,.92),(-.63,.91,.87,.92),
                (.74,.90,.85,.91),(1.55,.91,.79,.85),(2.13,.83,.71,.77),(2.29,.75,.68,.72)],
         axles, .326, .17, .27)
    cabin(mesh, [(-1.54,.69,.84,.94,.86),(-1.27,.77,.87,1.08,.89),(-.78,.79,.88,1.43,.88),
                 (-.33,.79,.89,1.48,.90),(.43,.77,.86,1.46,.90),(1.04,.73,.82,.93,.87)], 'Glass')
    cabin(mesh, [(-.86,.653,1.391,1.419,.99),(-.70,.681,1.412,1.463,.99),(-.31,.694,1.45,1.504,.99),
                 (.39,.673,1.427,1.486,.98),(.52,.638,1.409,1.457,.99)], 'Paint')
    for side in (-1,1):
        mesh.box(side*.755,1.124,-.20,.064,.49,.103,'Dark')
        mesh.box(side*.899,.807,.20,.047,.033,.19,'Trim',.015)
        mesh.box(side*.901,.807,-.61,.045,.033,.19,'Trim',.015)
        mesh.box(side*.876,.408,-.02,.061,.075,1.62,'Dark')
    wheels(mesh,axles,1.575,.326,.114)
    front_and_rear(mesh,2.27,-2.31,.622,.592,.404,.116,.77)
    mirrors(mesh,.882,1.038,.72)
    return mesh


def van():
    mesh = Mesh()
    axles=(-1.57,1.57)
    body(mesh,[(-2.63,.92,1.10,1.14),(-2.53,1.01,1.15,1.22),(-1.86,1.04,1.17,1.22),
               (1.27,1.02,1.15,1.23),(2.18,.99,1.08,1.14),(2.59,.89,.89,.99)], axles,.373,.235,.38)
    cabin(mesh,[(-2.55,.95,1.12,2.13,.92),(-2.37,.99,1.13,2.25,.97),(-1.87,1.0,1.14,2.29,.96),
                (.93,.98,1.12,2.27,.94),(1.39,.96,1.11,2.16,.90),(2.08,.89,1.08,1.26,.85)],'Paint')
    cabin(mesh,[(1.28,.88,1.195,2.210,.94),(1.44,.90,1.16,2.127,.94),
                (2.093,.84,1.092,1.285,.89)],'Glass')
    for side in (-1,1):
        for z, longitudinal in ((.84,1.03),(-.38,1.01),(-1.53,1.02)):
            mesh.box(side*.962,1.729,z,.075,.67,longitudinal,'Glass',.038)
        mesh.box(side*1.043,1.105,-.80,.054,.025,1.66,'Dark',.009)
        mesh.box(side*1.026,.96,.30,.043,.045,.21,'Trim',.012)
        mesh.box(side*.995,.385,-.10,.10,.13,2.06,'Dark',.026)
    mesh.box(0,1.72,-2.523,1.69,.60,.13,'Glass',.055)
    mesh.box(0,1.76,-2.592,.064,.66,.05,'Paint',.012)
    wheels(mesh,axles,1.76,.373,.137)
    front_and_rear(mesh,2.59,-2.63,.814,.71,.307,.135,.86)
    mirrors(mesh,.98,1.363,1.71)
    return mesh


def truck():
    mesh = Mesh()
    axles = (-3.78,-2.35,3.65)
    mesh.box(0,.78,-.25,1.63,.50,9.45,'Dark',.08)
    mesh.box(0,2.53,-1.57,2.49,2.62,6.86,'Cargo',.065)
    for side in (-1,1):
        mesh.box(side*1.239,1.27,-1.57,.07,.145,6.86,'Trim',.022)
        mesh.box(side*1.244,3.76,-1.57,.065,.109,6.84,'Trim',.022)
        mesh.box(side*1.17,.70,-.25,.12,.175,2.78,'Trim',.023)
        mesh.box(side*1.06,1.02,4.41,.30,.31,.72,'Dark',.045)
        for z in (-4.65,-2.26,.10,1.62):
            mesh.box(side*1.257,1.41,z,.06,.068,.155,'RearLamp',.015)
        for x in (.065,1.13):
            mesh.box(side*x,2.54,-5.013,.071,2.37,.069,'Trim',.018)
        for y in (1.65,2.44,3.31):
            mesh.box(side*.62,y,-5.032,.22,.09,.089,'Dark',.015)
    body(mesh,[(1.99,1.04,1.93,2.03),(2.35,1.16,2.00,2.08),(4.30,1.19,1.98,2.06),
               (4.86,1.12,1.91,1.98),(4.99,1.05,1.86,1.90)], (3.65,), .491, .42,.62)
    cabin(mesh,[(2.10,1.09,1.91,3.33,.97),(2.38,1.15,1.92,3.48,.99),
                (4.10,1.16,1.91,3.45,.98),(4.55,1.12,1.90,3.36,.96),(4.90,1.02,1.86,2.19,.92)],'Paint')
    cabin(mesh,[(4.54,1.055,2.11,3.394,.97),(4.67,1.052,2.007,3.003,.96),
                (4.925,1.002,1.994,2.205,.97)],'Glass')
    for side in (-1,1):
        mesh.box(side*1.130,2.654,3.61,.092,.80,1.32,'Glass',.042)
        mesh.box(side*1.180,1.988,3.01,.06,.064,.29,'Trim',.018)
        for axle in axles[:2]:
            mesh.box(side*1.01,1.067,axle,.441,.105,1.16,'Dark',.030)
    wheels(mesh,axles,1.98,.491,.191)
    front_and_rear(mesh,4.99,-5.03,.96,.906,.43,.176,1.22)
    mesh.box(0,1.56,4.994,1.54,.42,.10,'Dark',.055)
    for dy in (1.43,1.54,1.65):
        mesh.box(0,dy,5.054,1.44,.025,.026,'Trim',.008)
    mesh.box(0,.67,-5.095,2.23,.204,.17,'Dark',.041)
    mirrors(mesh,1.15,2.38,4.41)
    return mesh


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('directory', type=Path)
    folder = parser.parse_args().directory
    folder.mkdir(parents=True, exist_ok=True)
    for name, model in (('Sedan',sedan), ('Van',van), ('Truck',truck)):
        model().write(folder / f'RoadTraffic{name}.glb')
