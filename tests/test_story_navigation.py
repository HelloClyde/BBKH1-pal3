"""Regress shared script owners and unreachable fragments of a trigger union."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/legacy_assets'))
from pal3_story_navigation import group_entry_owners, route_to_trigger, walkable_trigger_cells


class StoryNavigationTests(unittest.TestCase):
    def metadata(self):
        return dict(layers=[(0, 0, 65536, 65536, 8, 5, 0, 40)],
            cells=[(0, int(z == 2 or (x == 5 and z == 1)))
                   for z in range(5) for x in range(8)],
            nodes=[dict(id=15, layer=0, proc=1003, active=1, box=(6, 2, 6, 2)),
                   dict(id=62, layer=0, proc=1003, active=1, box=(5, 1, 5, 2)),
                   dict(id=63, layer=0, proc=1003, active=1, box=(5, 3, 5, 4))])

    def test_same_script_keeps_all_objects_and_roles(self):
        owners = group_entry_owners([(1003, ('node', 15)), (1003, ('node', 62)),
            (1003, ('node', 63)), (1003, ('role', 1)), (1003, ('node', 15))])
        self.assertEqual(owners[1003], [('node', 15), ('node', 62), ('node', 63), ('role', 1)])

    def test_unwalkable_last_fragment_does_not_hide_valid_entrances(self):
        metadata = self.metadata()
        self.assertEqual(walkable_trigger_cells(metadata, metadata['nodes'][-1]), [])
        route = route_to_trigger(metadata, (1, 2), 0, {15, 62, 63})
        self.assertEqual(route['object_ids'], [62])
        self.assertEqual(route['path'], [(x, 2) for x in range(1, 6)])
        self.assertIsNone(route_to_trigger(metadata, (1, 2), 0, {63}))

    def test_other_scene_portal_cannot_be_used_as_walking_corridor(self):
        metadata = self.metadata()
        metadata['nodes'].append(dict(id=9, layer=0, proc=999, active=1, box=(3, 2, 3, 2)))
        self.assertIsNone(route_to_trigger(metadata, (1, 2), 0, {15, 62, 63}))
        metadata['nodes'][-1]['active'] = 0
        self.assertIsNotNone(route_to_trigger(metadata, (1, 2), 0, {15, 62, 63}))

    def test_live_obstacle_does_not_change_the_navigation_grid(self):
        metadata = self.metadata()
        original = list(metadata['cells'])
        self.assertIsNone(route_to_trigger(metadata, (1, 2), 0, {15, 62, 63},
                                         blocked_cells={(3, 2)}))
        self.assertEqual(metadata['cells'], original)


if __name__ == '__main__':
    unittest.main()
