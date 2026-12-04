"""Navigation helpers for offline story tests; never alter game scene data.

A script can be registered by multiple distinct objects. Keep those owners
separate, and use each object's NAV rectangle rather than its model origin.
"""
from collections import defaultdict, deque


def group_entry_owners(entries):
    grouped = defaultdict(list)
    for procedure, owner in entries:
        owner = tuple(owner)
        if owner not in grouped[procedure]:
            grouped[procedure].append(owner)
    return dict(grouped)


def walkable_trigger_cells(metadata, node):
    layer = node['layer']
    if not 0 <= layer < len(metadata['layers']):
        return []
    _, _, _, _, width, height, first, count = metadata['layers'][layer]
    x0, z0, x1, z1 = node['box']
    if (x0, z0, x1, z1) == (0, 0, 0, 0) or x0 > x1 or z0 > z1:
        return []
    return [(x, z) for z in range(max(0, z0), min(height, z1 + 1))
            for x in range(max(0, x0), min(width, x1 + 1))
            if z * width + x < count and
            metadata['cells'][first + z * width + x][1] > 0]


def route_to_trigger(metadata, start, layer, node_ids, avoid_other_triggers=True,
                     blocked_cells=()):
    """Return a walkable four-neighbour route to any specified live owner."""
    _, _, _, _, width, height, first, count = metadata['layers'][layer]
    goals = {}
    blocked = set()
    for node in metadata['nodes']:
        if node['layer'] != layer:
            continue
        cells = walkable_trigger_cells(metadata, node)
        if node['id'] in node_ids:
            for cell in cells:
                goals.setdefault(cell, []).append(node['id'])
        elif avoid_other_triggers and node.get('active', True):
            blocked.update(cells)
    blocked.difference_update(goals)
    blocked.update(blocked_cells)
    parent = {tuple(start): None}
    queue = deque(parent)
    while queue:
        cell = queue.popleft()
        if cell in goals:
            path = []
            end = cell
            while cell is not None:
                path.append(cell)
                cell = parent[cell]
            return dict(object_ids=goals[end], path=path[::-1], goal=end)
        x, z = cell
        for target in ((x + 1, z), (x, z + 1), (x - 1, z), (x, z - 1)):
            tx, tz = target
            index = tz * width + tx
            if (target in parent or target in blocked or
                    not 0 <= tx < width or not 0 <= tz < height or
                    not 0 <= index < count or
                    metadata['cells'][first + index][1] == 0):
                continue
            parent[target] = cell
            queue.append(target)
    return None
