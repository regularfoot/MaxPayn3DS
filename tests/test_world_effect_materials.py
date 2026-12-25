"""Light volumes must not become opaque room walls or erase later smoke."""
from io import BytesIO
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace as N
import struct
import sys
import unittest
from PIL import Image
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
from campaign_materials import MaterialRule,static_triangles,volumetric_material,volumetric_mesh
from native_texture import RGBA8,RGBA4
from pack_campaign import pack_level,panorama_strips
RULES={'nocollision':MaterialRule(0,True,True,True,15),'metal':MaterialRule(7,True,True,True,15)}
def material(name,color):
    out=BytesIO();image=color if isinstance(color,Image.Image) else Image.new('RGBA',(32,64),color)
    image.save(out,format='PNG')
    # Materials are used as memoization keys just like original reader objects.
    class Material:pass
    m=Material();m.material_name=name;m.category_name='nocollision';m.alpha_texture=None
    m.diffuse_texture=type('Texture',(),{'data':out.getvalue()})()
    return m

def mesh(materials,prop=False,solid=False):
    points=[N(x=0.,y=0.,z=0.),N(x=1.,y=0.,z=0.),N(x=0.,y=1.,z=0.)]
    coords=[N(vertex_idx=i,uv=N(u=0.,v=0.),lightmap_uv=N(u=.5,v=.5)) for i in range(3)]
    transform=[[1,0,0],[0,1,0],[0,0,1],[0,0,0]]
    return N(vertices=N(vertices=points),texture_vertices=N(texture_vertices=coords),
             polygons=N(polygons=[N(id=i,material=m,normal=(0,0,1),lightmap=None,texture_vertex_idx=0,num_vertices=3) for i,m in enumerate(materials)]),
             static_mesh_id=0,shared_name='::room::lamp::halo.DO',
             config=N(dynamic_collisions=solid,bullet_collisions=False),
             properties=N(room_id=0,object_to_room_transform=transform))

def pack(static,props,limit=128):
    level=N(rooms=N(rooms=[N(id=0,name='::room',static_meshes=[0])]),exits=N(exits=[]),dynamic_meshes=N(dynamic_meshes=props),
            waypoints=N(waypoints=[N(shared_name='start',object_properties=N(room_id=0,object_to_room_transform=[[1,0,0],[0,1,0],[0,0,1],[0,0,0]]))]),
            static_meshes=N(static_meshes=[static]),bsp=N(vertices=N(vertices=[]),polygons=N(polygons=[])))
    with TemporaryDirectory() as work:
        out=Path(work)/'fixture.mpc';pack_level(level,{'id':'synthetic','playerstartingplace':'start'},[],out,RULES,limit)
        raw=out.read_bytes()
    rooms,images=struct.unpack_from('<2I',raw,4);offsets=struct.unpack_from('<'+'I'*(rooms+images+2),raw,36)
    at=offsets[1];batches=struct.unpack_from('<I',raw,at+64)[0]
    return [struct.unpack_from('<HHiI',raw,at+80+12*i) for i in range(batches)],raw,offsets

class EffectMaterials(unittest.TestCase):
    def test_projected_light_keeps_depth_bias_and_uses_neutral_lightmap(self):
        from unittest.mock import patch
        names = [r'X:\ROOM\STAINEDGLASSLIGHT_64X128.JPG', 'neon-restaurant-liz-cab_b-dark.jpg',
                 'DANGERKEEPOUT01CB.JPG', 'blood_dragstain03_corner_128x128.jpg']
        decals = [material(name, (i, 0, 0, 255)) for i, name in enumerate(names)]
        for m in decals:
            m.category_name = 'graffiti'
        with patch.dict(RULES, graffiti=MaterialRule(0,True,True,False,15)):
            batches, _, _ = pack(mesh(decals), [])
        self.assertEqual(len(batches), 4)
        self.assertTrue(all(b & 0x2000 for b, *_ in batches))
        self.assertEqual(sorted(l for _, l, _, _ in batches), [0x4000, 0x4000, 0x8001, 0x8001])

    def test_sky_seam_wrap_winding_and_padding(self):
        image=Image.new('RGBA',(2048,128))
        for x in range(2048):
            image.putpixel((x,0),(x%256,x//256,0,255))
        # A pole triangle spanning the panorama, including the wrap at u=0.
        data=b''.join(struct.pack('<7f',x,y,1,x,-y,.5,.5)
                      for x,y in [(-.05,0),(.95,0),(.5,1)])
        area=0
        parts=list(panorama_strips(image,data))
        self.assertEqual(len(parts),3)
        for strip,raw in parts:
            self.assertEqual(strip.size,(1024,128))
            r,g,_,_=strip.getpixel((0,0))
            origin=r+256*g
            vertices=list(struct.iter_unpack('<7f',raw))
            for x,y,z,u,v,l,m in vertices:
                self.assertTrue(.15<=u<=.85)
                self.assertAlmostEqual((origin+1024*u-2048*x)/2048,round((origin+1024*u-2048*x)/2048),places=6)
                self.assertEqual((z,v,l,m),(1,-y,.5,.5))
            for a,b,c in zip(vertices[::3],vertices[1::3],vertices[2::3]):
                signed=(b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1])
                self.assertGreater(signed,0)
                area+=signed/2
        self.assertAlmostEqual(area,.5,places=6)

    def test_optional_mips_leave_base_texture_bytes_unchanged(self):
        image=Image.effect_noise((512,256),50).convert('RGB')
        mats=[material('wall'+str(i),image) for i in range(6)]
        _,raw,offsets=pack(mesh(mats),[],512)
        _,base,low=pack(mesh(mats),[],256)
        # Four 256 KiB top levels fit the existing one MiB budget.
        self.assertEqual(struct.unpack_from('<I4sI2HI',raw,offsets[0]),(0,b'HQ01',2,6,7,0))
        for index in range(2,8):
            i=index+2
            self.assertEqual(raw[offsets[i]+8+512*256*2:offsets[i+1]],base[low[i]+8:low[i+1]])

    def test_missing_trail_support_uses_only_the_authored_top(self):
        corner=material('Blood_DragStain03_Corner_128x128.JPG',(160,0,0,255))
        overlay=material('BLOODFLOW01',(180,0,0,128))
        corner.category_name=overlay.category_name='graffiti'
        room=mesh([corner,overlay,corner])
        points=[N(x=x,y=7.,z=z) for x,z in [(0,0),(0,1),(1,0)]]
        room.vertices.vertices=points
        top,flow,underside=room.polygons.polygons
        top.normal=flow.normal=(0,1,0)
        underside.normal=(0,-1,0)
        bsp=N(vertices=N(vertices=points),polygons=N(polygons=[]))
        level=N(static_meshes=N(static_meshes=[room]),bsp=bsp)
        expected=[(0,(0,7.,0),(0,7.,1),(1,7.,0),1,'externalwall')]
        self.assertEqual(list(static_triangles(level)),expected)
        # A disc that already supplies the face must keep exactly one copy.
        bsp.polygons.polygons.append(N(static_mesh_id=0,polygon_id=top.id,
                                      vertex_idx=0,num_vertices=3,normal=N(y=1)))
        self.assertEqual(list(static_triangles(level)),expected)
        corner.category_name='nodecals'
        self.assertEqual(list(static_triangles(level)),[expected[0][:-1]+('nodecals',)])

    def test_dim_halo_keeps_gradients_and_cannot_write_depth(self):
        batches,raw,offsets=pack(mesh([material('HALO03.JPG',(120,180,240,59))]),[])
        base,light,owner,count=batches[0]
        self.assertEqual((light>>14,base>>14,owner,count),(2,0,-1,3))
        start=offsets[2+(base&0x1fff)]
        self.assertEqual(raw[start+4],RGBA8)
        self.assertTrue(all(a<255 for a in raw[start+8:start+8+32*64*4:4]))
        ordinary,_,_=pack(mesh([material('mist',(120,180,240,59))]),[])
        self.assertEqual((ordinary[0][1]>>14,ordinary[0][0]>>14),(1,0))
    def test_translucent_physical_water_tank_keeps_authored_depth(self):
        tank=material('WATERCOOLER_CONTAINER01_64X64.JPG',(120,180,240,238))
        tank.category_name='metal'
        batches,raw,offsets=pack(mesh([tank]),[])
        base,light,_,_=batches[0]
        self.assertEqual((base>>14,light>>14),(1,1))
        self.assertEqual(raw[offsets[2+(base&0x1fff)]+4],RGBA8)
    def test_surface_with_opaque_core_keeps_its_depth_pass(self):
        image=Image.new('RGBA',(32,64),(120,180,240,59));image.paste((120,180,240,255),(0,0,16,64))
        batches,raw,offsets=pack(mesh([material('glass',image)]),[])
        base,light,_,_=batches[0]
        self.assertEqual((base>>14,light>>14),(1,1))
        self.assertEqual(raw[offsets[2+(base&0x1fff)]+4],RGBA4)
    def test_entire_nonphysical_cone_adds_light_including_black_cap(self):
        cone=mesh([material('LIGHT_VOLUMETRIC.TGA',(255,255,255,255)),material('GREEN4.JPG',(0,128,0,255)),
                   material('BLACK.TGA',(0,0,0,255)),material('LIGHT_VOLUN_RED_NEW.TGA',(128,0,0,255))],True)
        cone.config.bullet_collisions=True
        self.assertTrue(volumetric_mesh(cone,RULES))
        batches,_,_=pack(mesh([]),[cone])
        self.assertEqual(len(batches),4)
        self.assertTrue(all(light>>14==2 and base>>14==0 and owner==0 for base,light,owner,_ in batches))
        self.assertTrue(all(light&0x1fff==1 for _,light,_,_ in batches))
    def test_lamp_housing_and_ordinary_room_materials_stay_separate(self):
        housing=material('fixture',(80,80,80,255));housing.category_name='metal'
        cone=mesh([material('LIGHT_VOLUMETRIC.TGA',(255,255,255,255)),housing],True,True)
        self.assertFalse(volumetric_mesh(cone,RULES))
        self.assertFalse(volumetric_material('metal_beam.jpg'));self.assertFalse(volumetric_material('light_voluntary.jpg'))
        self.assertTrue(volumetric_material('C:\\textures\\LIGHT_VOLUN_RED_NEW.TGA'))
        self.assertFalse(volumetric_mesh(mesh([material('BLACK.TGA',(0,0,0,255))],True),RULES))
if __name__=='__main__':unittest.main()
