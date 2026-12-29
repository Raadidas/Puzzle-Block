# Builds banner.cgfx: python3 convert_banner.py <pycgfx dir> banner.glb banner.cgfx (GPL-3.0, adapted from Themezer-3DS)
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Themezer-3DS contributors
# Converts banner.gltf to the HOME Menu banner CGFX with pycgfx, then gives it the structure of hardware-tested banners
# (github.com/Epic0522/ClouDS-Music-FA, whose banner.cgfx is the reference):
# - every mesh bound to its node by name (pycgfx leaves mesh_node_name empty)
# - matte materials: pycgfx's PBR conversion adds a strong white specular term that washes the banner out under the
#   HOME Menu's light, so the specular stage is bypassed and diffuse lighting stays
# - a lighting floor on the logo: its texture mixed back in at LIGHT_FLOOR, so the rounded edge doesn't go dark where
#   it turns away from the light (--no-light-floor leaves it out)
# - the wordmark ("name") unlit, straight from its texture, and a Y-axis billboard; with --name-uv-zoom Z its
#   materials show only the middle Z of their texture (make_banner.py --uv-zoom Z draws the letters for that)
# - with make_banner.py --spin, the logo's spin as a plain Y angle, clockwise seen from above (pycgfx turns the
#   quaternions into Euler angles that flip past 90 degrees)
# - the icon art and the wordmark layers as ETC1A4 instead of pycgfx's RGBA4, whose 16 levels per channel put visible
#   stripes in the gradient. Not plain ETC1: the HOME Menu scrambles that (blocks out of place, tested on hardware),
#   while ETC1A4 shows correctly. --rgba4-logo keeps the icon art in RGBA4.
# - no skinning, no bone index or weight streams, and only ordinary transform animation members with every channel a
#   curve (pycgfx marks unanimated channels as ignored, which the reference never does)
# - with --name-la8, the wordmark layers as LA8 (white, alpha) instead, as the HOME Menu hangs when it filters ETC1A4,
#   and the fill takes its colour from its vertex colours
# usage: convert_banner.py <pycgfx dir> <banner.gltf> <banner.cgfx> [--rgba4-logo] [--no-light-floor] [--name-uv-zoom Z]
#        [--name-la8] [--name-like-2d-banner]
# - with --name-like-2d-banner, the wordmark's textures set up exactly like bannertool's 2D banner, which the HOME Menu
#   filters smoothly: RGBA4 with its GL format and type filled in, texture parameters 0x2206 (linear both ways, no
#   bit 0; pycgfx writes its filters one bit too low, which leaves bit 0 set) and a linear minification filter. Every
#   sampler also gets the LOD bias that ends the record, which pycgfx leaves out (the console reads 4 bytes too far).
# - every texture's data on a 128-byte boundary of the file, as in bannertool's and ClouDS's banners (pycgfx uses 16;
#   the HOME Menu hung whenever it filtered such a texture linearly)
# - with --name-linear, the wordmark's textures filtered linearly both ways (texture parameters 0x6, clamped to the
#   edge); --logo-linear does the same for the icon art and its side
import math, os, sys
sys.path.insert(0, sys.argv[1])
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image
import gltflib
import main as pycgfx
import struct as _struct
from cgfx import mtob as _mtob
from cgfx.shared import Reference as _Reference

# the full standard sampler record (SPICA's GfxTextureSamplerStd): type, owner, min filter, border colour, LOD bias
_mtob.TextureSampler.struct = _struct.Struct("Iiiffff" + "f")
_mtob.TextureSampler.lod_bias = 0.0
_mtob.TextureSampler.values = lambda self: (self.type, _Reference(self.owner), self.min_filter, self.border_color, self.lod_bias)
from cgfx.shared import StringTable as _StringTable


class _ImagTable(_StringTable):
    # every IMAG entry padded to a multiple of 128 bytes, so each one starts on a 128-byte boundary of the table
    @staticmethod
    def correct(s):
        return s.encode() + b"\0" if isinstance(s, str) else s + b"\0" * (-len(s) % 128)


class _Strings(_StringTable):
    # padded so the IMAG header after it ends on a 128-byte boundary of the file
    def prepare(self, offset):
        self.offset = offset
        self.padding = -(offset + self.total + 8) % 128
        self.total += self.padding
        return offset + self.total


def write_aligned(cgfx):
    # pycgfx's write() with the two tables above
    strings, imag = _Strings(), _ImagTable()
    offset = cgfx.prepare(0, strings, imag)
    offset = strings.prepare(offset)
    cgfx.data.section_size = offset - cgfx.data.offset
    assert not imag.empty()
    cgfx.header.nr_blocks = 2
    offset = imag.prepare(offset + 8)
    cgfx.header.file_size = offset
    data = cgfx.write(strings, imag) + strings.write()
    return data + b"IMAG" + imag.size().to_bytes(4, "little") + imag.write()


from cgfx.shared import ColorFloat, Matrix, Vector4
from cgfx.mtob import FragmentLightingFlags, ConstantColorSource
from cgfx.canm import CANMBoneTransform, PrimitiveType, FloatAnimationCurve
from cgfx.primitives import VertexAttributeUsage
from cgfx.sobj import BillboardMode
from cgfx.txob import TextureFormat


from cgfx import swizzler
src, dst = sys.argv[2], sys.argv[3]
cgfx = pycgfx.convert_gltf(gltflib.GLTF.load(src, load_file_resources=True))
model = cgfx.data.models['COMMON']; assert model is not None
bones = set(model.skeleton.bones)
for mesh in model.meshes.data.contents:
    node = mesh.name.split('_')[0].replace('Mesh', '')
    assert node in bones, (mesh.name, bones)
    mesh.mesh_node_name = node
# flat pictures: show the texture exactly as drawn, no lighting; sampled like bannertool's own banner
for name in model.materials:
    m = model.materials[name]
    m.material_color.constant[0] = ColorFloat(0, 0, 0, 1)
    st = m.fragment_shader.texture_combiners
    st[0].src_rgb, st[0].combine_rgb = 0x003, 0
    st[0].src_alpha, st[0].combine_alpha = 0x003, 0
    for i in (1, 2):
        st[i].src_rgb, st[i].combine_rgb = 0xFFF, 0
    m.fragment_shader.fragment_lighting.flags = FragmentLightingFlags(0)
    m.fragment_shader.fragment_lighting_table.distribution_0_sampler = None
    for mapper in m.texture_mappers:
        if mapper is None: continue
        mapper.commands[2].head = 0x2206
        mapper.sampler.min_filter = 1
        mapper.sampler.border_color = ColorFloat(0, 0, 0, 1)
import io, struct
raw = open(src, 'rb').read(); n = struct.unpack_from('<I', raw, 12)[0]
import json; j = json.loads(raw[20:20+n]); blob = raw[28+n:]
for name, image in zip(list(cgfx.data.textures), j['images']):
    v = j['bufferViews'][image['bufferView']]; o = v.get('byteOffset', 0)
    img = Image.open(io.BytesIO(blob[o:o+v['byteLength']])).convert('RGBA')
    img = img.point(lambda p: min(255, (p * 15 + 127) // 255 * 17))
    t = cgfx.data.textures[name]; assert img.size == (t.width, t.height)
    t.hw_format = TextureFormat.RGBA4; t.gl_format, t.gl_type = 0x6752, 0x8033
    t.pixel_based_image.data = swizzler.swizzle(img.transpose(Image.Transpose.FLIP_TOP_BOTTOM), TextureFormat.RGBA4)
for shape in model.shapes.data.contents:
    for ps in shape.primitive_sets.data.contents: assert ps.skinning_mode == 0
anim = cgfx.data.skeletal_animations['COMMON']; assert anim is not None
for k in anim.member_animations_data:
    mm = anim.member_animations_data[k]
    chans = ('scale_x','scale_y','scale_z','rot_x','rot_y','rot_z','pos_x','pos_y','pos_z')
    have = [c for c in chans if isinstance(getattr(mm, c), FloatAnimationCurve)]
    print(k, 'keyed', have, [(key.frame, round(key.value, 3)) for key in mm.scale_x.segments[0].keys][:6])
print('frames', anim.frame_size, 'loop', getattr(anim, 'loop_mode', None), 'textures', list(cgfx.data.textures))
data = write_aligned(cgfx); assert len(data) < 512 * 1024
i = 0
while (i := data.find(b'TXOB', i)) >= 0:
    if struct.unpack_from('<I', data, i - 4)[0] == 0x20000011:
        pbi = i + 52 + struct.unpack_from('<i', data, i + 52)[0]
        at = pbi + 12 + struct.unpack_from('<i', data, pbi + 12)[0]
        assert at % 128 == 0
    i += 4
open(dst, 'wb').write(data); print(len(data), 'bytes')
