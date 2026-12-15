"""Regression checks for authored coplanar front/back course surfaces."""
import copy
import unittest
from gt4_track_mesh import split_paired_course_faces

class CourseSides(unittest.TestCase):
    def fixture(self):
        material={'name':'fence','doubleSided':True,'extras':{'gt2pc':{'coursePass':{'kind':'main','blend':False,'failure':False}}}}
        front=[(0,0,0,0,0,1),(1,0,0,1,0,1),(0,1,0,0,1,1)]
        back=[(*v[:5],.3) for v in reversed(front)]
        return [material],front,back

    def test_preserves_both_authored_colours_and_unpaired_faces(self):
        materials,front,back=self.fixture();other=[(v[0]+2,*v[1:]) for v in front]
        groups={0:front+back+other};original=copy.deepcopy(materials[0])
        split_paired_course_faces(groups,materials,{})
        self.assertEqual(groups[0],other)
        self.assertEqual(groups[1],front+back)
        self.assertFalse(materials[1]['doubleSided'])
        self.assertEqual(materials[0],original)
        self.assertEqual(materials[1]['extras'],original['extras'])

    def test_same_winding_or_nearby_faces_remain_unchanged(self):
        for variant in ('same','near'):
            materials,front,back=self.fixture()
            second=front if variant=='same' else [(v[0],v[1],v[2]+1e-6,*v[3:]) for v in back]
            groups={0:front+second};before=copy.deepcopy(groups)
            split_paired_course_faces(groups,materials,{})
            self.assertEqual(groups,before);self.assertEqual(len(materials),1)

    def test_special_passes_remain_unchanged(self):
        for field,value in [('blend',True),('failure',True),('kind','glareMask')]:
            materials,front,back=self.fixture();materials[0]['extras']['gt2pc']['coursePass'][field]=value
            groups={0:front+back};before=copy.deepcopy(groups)
            split_paired_course_faces(groups,materials,{})
            self.assertEqual(groups,before);self.assertEqual(len(materials),1)

    def test_opposite_quad_diagonals_and_partial_overlap(self):
        materials,_,_=self.fixture()
        a,b,c,d=[(x,y,0,0,0,1) for x,y in ((0,0),(1,0),(1,1),(0,1))]
        front=[a,b,c,a,c,d];back=[a,d,b,b,d,c]
        groups={0:front+back};split_paired_course_faces(groups,materials,{})
        self.assertEqual(groups[0],[]);self.assertEqual(groups[1],front+back)
        materials,_,_=self.fixture();groups={0:front+[a,d,b]}
        split_paired_course_faces(groups,materials,{})
        self.assertEqual(groups[0],front)

    def test_material_reused_across_models(self):
        materials,front,back=self.fixture();cache={}
        for _ in range(2):
            groups={0:front+back};split_paired_course_faces(groups,materials,cache)
            self.assertEqual(groups[1],front+back)
        self.assertEqual(len(materials),2)

if __name__=='__main__': unittest.main()
